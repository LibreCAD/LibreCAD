# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the workflow's actual PowerShell against mocked Store responses.
require 'yaml'
require 'json'
require 'open3'
require 'tmpdir'
root = File.expand_path('../..', __dir__)
pwsh = ENV.fetch('TEST_PWSH', 'pwsh')
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-store-submit.yml'))
step = workflow.fetch('jobs').fetch('submit').fetch('steps').find { |s| s['name'] == 'Check for a submission in progress' }
abort 'eligibility step not found' unless step
Dir.mktmpdir('eligibility-') do |dir|
  File.write(File.join(dir, 'actual.ps1'), step.fetch('run'))
  File.write(File.join(dir, 'test.ps1'), <<~'PS')
    $ErrorActionPreference = 'Stop'
    function msstore {
      $global:LASTEXITCODE = if ($env:FAIL_COMMAND -eq $args[0]) { 1 } else { 0 }
      if ($args[0] -eq 'apps') { return $env:MOCK_APP }
      if ($args[0] -eq 'submission') { return $env:MOCK_SUBMISSION }
      throw "Unexpected msstore invocation"
    }
    function Start-Sleep { param([int]$Seconds) }
    & $env:STEP_PATH
  PS
  product = '9P5HJRNLTNKR'
  app = {Id:product, PendingApplicationSubmission:nil, LastPublishedApplicationSubmission:{Id:'published-1'}}
  pending = app.merge(PendingApplicationSubmission:{Id:'pending-1'})
  tests = [
    ['automatic older',app,{id:'published-1',applicationPackages:[{version:'2.2.3609.0'}]},true,false,0,'true'],
    ['automatic equal',app,{id:'published-1',applicationPackages:[{version:'2.2.3610.0'}]},true,false,0,'false'],
    ['automatic newer',app,{id:'published-1',applicationPackages:[{version:'2.2.3611.0'}]},true,false,0,'false'],
    ['mixed published versions',app,{id:'published-1',applicationPackages:[{version:'2.2.3609.0'},{version:'2.2.3611.0'}]},true,false,0,'false'],
    ['automatic pending',pending,{id:'pending-1',status:'Certification'},true,false,0,'false'],
    ['manual without pending',app,{},false,false,0,'true'],
    ['manual pending',pending,{id:'pending-1',status:'Certification'},false,false,1,nil],
    ['manual replacement',pending,{id:'pending-1',status:'Certification'},false,true,0,'true'],
    ['missing packages',app,{id:'published-1',applicationPackages:[]},true,false,1,nil],
    ['wrong product',app.merge(Id:'WRONG'),{},true,false,1,nil],
    ['wrong published id',app,{id:'wrong',applicationPackages:[{version:'2.2.3609.0'}]},true,false,1,nil],
    ['bad pending id',app.merge(PendingApplicationSubmission:{Id:''}),{},true,false,1,nil],
    ['missing published id',app.merge(LastPublishedApplicationSubmission:nil),{},true,false,1,nil],
    ['bad version',app,{id:'published-1',applicationPackages:[{version:'invalid'}]},true,false,1,nil],
    ['missing version',app,{id:'published-1',applicationPackages:[{}]},true,false,1,nil],
    ['apps fails',app,{},true,false,1,nil,'apps'],
    ['submission fails',app,{id:'published-1',applicationPackages:[{version:'2.2.3609.0'}]},true,false,1,nil,'submission'],
  ]
  failures = 0
  tests.each_with_index do |(name, record, sub, automatic, replace, expected_status, expected_output, fail_command), index|
    output=File.join(dir, "out-#{index}")
    summary=File.join(dir, "summary-#{index}")
    File.write(output, ''); File.write(summary, '')
    env={'STEP_PATH'=>File.join(dir,'actual.ps1'),'GITHUB_OUTPUT'=>output,'GITHUB_STEP_SUMMARY'=>summary,
         'FAIL_COMMAND'=>fail_command.to_s,'MOCK_APP'=>JSON.generate(record),'MOCK_SUBMISSION'=>JSON.generate(sub),
         'MICROSOFT_STORE_PRODUCT_ID'=>product,'AUTOMATIC'=>automatic.to_s,'REPLACE_PENDING'=>replace.to_s,
         'package_version'=>'2.2.3610.0'}
    stdout,stderr,status=Open3.capture3(env,pwsh,'-NoLogo','-NoProfile','-File',File.join(dir,'test.ps1'))
    result=File.read(output)
    ok=status.exitstatus == expected_status && (expected_output.nil? || result.include?("submit=#{expected_output}"))
    failures+=1 unless ok
    puts "#{ok ? 'PASS' : 'FAIL'} #{name}: exit=#{status.exitstatus}, output=#{result.inspect}"
    puts "stdout=#{stdout.inspect}\nstderr=#{stderr.inspect}" unless ok
  end
  config = workflow.fetch('jobs').fetch('submit').fetch('steps').find { |s| s['name'] == 'Check the Store configuration' }
  abort 'configuration step not found' unless config
  config_path = File.join(dir, 'config.ps1')
  File.write(config_path, "$ErrorActionPreference = 'Stop'\n" + config.fetch('run'))
  base_env = {
    'AZURE_AD_TENANT_ID' => '00000000-0000-0000-0000-000000000001',
    'AZURE_AD_APPLICATION_CLIENT_ID' => '00000000-0000-0000-0000-000000000002',
    'AZURE_AD_APPLICATION_SECRET' => 'test-secret', 'SELLER_ID' => 'test-seller',
    'MICROSOFT_STORE_PRODUCT_ID' => product, 'IDENTITY_NAME' => 'LibreCAD.LibreCAD',
    'AUTOMATIC' => 'true', 'ALLOW_BRANCH_BUILD' => 'true', 'NO_COMMIT' => 'false',
    'REPLACE_PENDING' => 'false', 'IGNORE_WACK' => 'false'
  }
  [
    ['automatic safe configuration', {}, 0],
    ['automatic pending replacement', {'REPLACE_PENDING' => 'true'}, 1],
    ['automatic ignore WACK', {'IGNORE_WACK' => 'true'}, 1],
    ['automatic draft', {'NO_COMMIT' => 'true'}, 1],
    ['automatic tag build', {'ALLOW_BRANCH_BUILD' => 'false'}, 1],
    ['manual overrides', {'AUTOMATIC' => 'false', 'REPLACE_PENDING' => 'true', 'IGNORE_WACK' => 'true', 'NO_COMMIT' => 'true'}, 0]
  ].each do |name, override, expected|
    stdout, stderr, status = Open3.capture3(base_env.merge(override), pwsh, '-NoLogo', '-NoProfile', '-File', config_path)
    ok = status.exitstatus == expected
    failures += 1 unless ok
    puts "#{ok ? 'PASS' : 'FAIL'} #{name}: exit=#{status.exitstatus}"
    puts "stdout=#{stdout.inspect}\nstderr=#{stderr.inspect}" unless ok
  end
  exit 1 unless failures.zero?
end
