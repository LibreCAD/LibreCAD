# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the workflow's PowerShell guards with mocked GitHub data and local WACK reports.
require 'yaml'
require 'json'
require 'open3'
require 'tmpdir'
root = File.expand_path('../..', __dir__)
pwsh = ENV.fetch('TEST_PWSH', 'pwsh')
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-stable-router.yml'))
steps=workflow.fetch('jobs').fetch('submit').fetch('steps')
Dir.mktmpdir('store-guard-') do |dir|
  {'build'=>'Check the build run', 'recheck'=>'Recheck the stable head',
   'config'=>'Check the Store configuration', 'wack'=>'Check the App Certification Kit report'}.each do |key,name|
    step=steps.find{|s| s['name']==name} or abort "Missing workflow step #{name}"
    File.write(File.join(dir,"#{key}.ps1"),step.fetch('run'))
  end
  File.write(File.join(dir,'mock.ps1'), <<~'PS')
    $ErrorActionPreference = 'Stop'
    function gh {
      $path=$args[1]
      $kind = if ($path -match '/jobs\?') { 'jobs' } elseif ($path -match '/branches/') { 'branch' } else { 'run' }
      $global:LASTEXITCODE = if ($kind -eq $env:FAIL_COMMAND) { 1 } else { 0 }
      if ($kind -eq 'jobs') { return $env:MOCK_JOBS }
      if ($kind -eq 'branch') { return $env:MOCK_BRANCH }
      return $env:MOCK_RUN
    }
    & $env:STEP_PATH
  PS
  repo='LibreCAD/LibreCAD'
  run={path:'.github/workflows/build-all.yml',event:'push',head_repository:{full_name:repo},head_branch:'2.2.1',status:'completed',conclusion:'success',head_sha:'a'*40}
  branch={commit:{sha:'a'*40}}
  jobs={jobs:[{name:'PackageWindowsMsix',conclusion:'success'}]}
  cases=[
    ['build accepts completed run','build',run,branch,jobs,nil,0],
    ['build rejects in-progress run','build',run.merge(status:'in_progress'),branch,jobs,nil,1],
    ['build rejects failed run','build',run.merge(conclusion:'failure'),branch,jobs,nil,1],
    ['build rejects stale run','build',run,branch.merge(commit:{sha:'b'*40}),jobs,nil,1],
    ['build rejects pull request','build',run.merge(event:'pull_request'),branch,jobs,nil,1],
    ['build rejects wrong repo','build',run.merge(head_repository:{full_name:'other/repo'}),branch,jobs,nil,1],
    ['build rejects wrong workflow','build',run.merge(path:'.github/workflows/build-all.yml.bad'),branch,jobs,nil,1],
    ['build rejects wrong branch','build',run.merge(head_branch:'master'),branch,jobs,nil,1],
    ['build rejects missing job','build',run,branch,{jobs:[]},nil,1],
    ['build rejects failed job','build',run,branch,{jobs:[{name:'PackageWindowsMsix',conclusion:'failure'}]},nil,1],
    ['build rejects API error','build',run,branch,jobs,'run',1],
    ['recheck accepts current head','recheck',run,branch,jobs,nil,0],
    ['recheck rejects moved head','recheck',run,branch.merge(commit:{sha:'b'*40}),jobs,nil,1],
    ['recheck rejects missing SHAs','recheck',{}, {},jobs,nil,1],
    ['recheck rejects malformed SHA','recheck',run.merge(head_sha:'abc'),branch,jobs,nil,1],
    ['recheck rejects branch error','recheck',run,branch,jobs,'branch',1],
  ]
  failures=0
  check = lambda do |label,step,env,expected|
    env=env.merge('STEP_PATH'=>File.join(dir,"#{step}.ps1"))
    out,err,status=Open3.capture3(env,pwsh,'-NoLogo','-NoProfile','-File',File.join(dir,'mock.ps1'),chdir:dir)
    success=status.exitstatus==expected
    puts "#{success ? 'PASS' : 'FAIL'} #{label}: exit=#{status.exitstatus}"
    puts "stdout=#{out.inspect}\nstderr=#{err.inspect}" unless success
    failures+=1 unless success
  end
  cases.each do |label,step,run_data,branch_data,jobs_data,fail_kind,expected|
    env={'GITHUB_REPOSITORY'=>repo,'RUN_ID'=>'123',
      'MOCK_RUN'=>JSON.generate(run_data),'MOCK_BRANCH'=>JSON.generate(branch_data),
      'MOCK_JOBS'=>JSON.generate(jobs_data),'FAIL_COMMAND'=>fail_kind.to_s}
    check.call(label,step,env,expected)
  end

  config = {
    'AZURE_AD_TENANT_ID' => '00000000-0000-0000-0000-000000000001',
    'AZURE_AD_APPLICATION_CLIENT_ID' => '00000000-0000-0000-0000-000000000002',
    'AZURE_AD_APPLICATION_SECRET' => 'test-secret', 'SELLER_ID' => nil,
    'MICROSOFT_STORE_PRODUCT_ID' => '9P5HJRNLTNKR', 'IDENTITY_NAME' => 'LibreCAD.LibreCAD'
  }
  [
    ['valid configuration without seller ID', {}, 0],
    ['missing secret', {'AZURE_AD_APPLICATION_SECRET' => ''}, 1],
    ['invalid client ID', {'AZURE_AD_APPLICATION_CLIENT_ID' => 'invalid'}, 1],
    ['invalid product ID', {'MICROSOFT_STORE_PRODUCT_ID' => ''}, 1],
    ['missing identity', {'IDENTITY_NAME' => ''}, 1]
  ].each do |name, override, expected|
    check.call(name,'config',config.merge(override),expected)
  end

  wack={'OPERATION'=>'replace_failed','IDENTITY_NAME'=>'LibreCAD.LibreCAD','package_version'=>'2.2.3610.0'}
  check.call('automatic allows missing WACK','wack',wack.merge('OPERATION'=>'automatic'),0)
  check.call('replacement requires WACK','wack',wack,1)
  Dir.mkdir(File.join(dir,'wack'))
  report=<<~XML
    <REPORT APP_NAME="LibreCAD.LibreCAD" APP_VERSION="2.2.3610.0" PARTIAL_RUN="FALSE" OVERALL_RESULT="PASS">
      <TEST NAME="Mock" OPTIONAL="FALSE"><RESULT>PASS</RESULT></TEST>
    </REPORT>
  XML
  failed=report.sub('>PASS<','>FAIL<').sub('RESULT="PASS"','RESULT="WARNING"')
  [
    ['passes',report,0],
    ['accepts actual WACK CDATA',report.sub('>PASS<','><![CDATA[PASS]]><'),0],
    ['rejects a required CDATA failure',failed.sub('>FAIL<','><![CDATA[FAIL]]><'),1],
    ['allows an optional failure',failed.sub('OPTIONAL="FALSE"','OPTIONAL="TRUE"'),0],
    ['rejects a required failure',failed,1],
    ['rejects lowercase failure',failed.sub('>FAIL<','> fail <'),1],
    ['rejects a partial report',report.sub('PARTIAL_RUN="FALSE"','PARTIAL_RUN="TRUE"'),1],
    ['rejects another version',report.sub('2.2.3610.0','2.2.3609.0'),1],
    ['rejects another app',report.sub('LibreCAD.LibreCAD','LibreCAD.Beta'),1],
    ['rejects an unknown result',report.sub('>PASS<','>UNKNOWN<'),1]
  ].each do |label,xml,expected|
    File.write(File.join(dir,'wack','wack-report.xml'),xml)
    check.call("WACK #{label}",'wack',wack,expected)
  end
  exit 1 unless failures.zero?
end
