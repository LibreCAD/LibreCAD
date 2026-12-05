# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the workflow's build and upload checks against mocked GitHub APIs.
require 'yaml'
require 'json'
require 'open3'
require 'tmpdir'
root = File.expand_path('../..', __dir__)
pwsh = ENV.fetch('TEST_PWSH', 'pwsh')
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-store-submit.yml'))
steps=workflow.fetch('jobs').fetch('submit').fetch('steps')
run_step=steps.find{|s| s['name']=='Check the build run'}.fetch('run')
upload_step=steps.find{|s| s['name']=='Upload to a draft submission'}.fetch('run')
Dir.mktmpdir('store-guard-') do |dir|
  File.write(File.join(dir,'build.ps1'),run_step)
  File.write(File.join(dir,'upload.ps1'),upload_step)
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
    function msstore {
      $global:LASTEXITCODE=0
      'published' | Out-File -FilePath $env:PUBLISH_LOG -Append
    }
    & $env:STEP_PATH
  PS
  repo='LibreCAD/LibreCAD'
  run={path:'.github/workflows/build-all.yml',event:'push',head_repository:{full_name:repo},head_branch:'2.2.1',status:'completed',conclusion:'success',head_sha:'a'*40}
  branch={commit:{sha:'a'*40}}
  jobs={jobs:[{name:'PackageWindowsMsix',conclusion:'success'}]}
  cases=[
    ['build accepts completed run','build',run,branch,jobs,true,nil,0,false],
    ['build rejects in-progress run','build',run.merge(status:'in_progress'),branch,jobs,true,nil,1,false],
    ['build rejects failed run','build',run.merge(conclusion:'failure'),branch,jobs,true,nil,1,false],
    ['build rejects stale run','build',run,branch.merge(commit:{sha:'b'*40}),jobs,true,nil,1,false],
    ['build rejects pull request','build',run.merge(event:'pull_request'),branch,jobs,true,nil,1,false],
    ['build rejects wrong repo','build',run.merge(head_repository:{full_name:'other/repo'}),branch,jobs,true,nil,1,false],
    ['build rejects wrong branch','build',run.merge(head_branch:'master'),branch,jobs,true,nil,1,false],
    ['build rejects missing job','build',run,branch,{jobs:[]},true,nil,1,false],
    ['build rejects failed job','build',run,branch,{jobs:[{name:'PackageWindowsMsix',conclusion:'failure'}]},true,nil,1,false],
    ['build rejects API error','build',run,branch,jobs,true,'run',1,false],
    ['upload accepts current head','upload',run,branch,jobs,true,nil,0,true],
    ['upload rejects moved head','upload',run,branch.merge(commit:{sha:'b'*40}),jobs,true,nil,1,false],
    ['upload rejects missing SHAs','upload',{}, {},jobs,true,nil,1,false],
    ['upload rejects malformed SHA','upload',run.merge(head_sha:'abc'),branch,jobs,true,nil,1,false],
    ['upload rejects branch error','upload',run,branch,jobs,true,'branch',1,false],
    ['manual upload retains old behavior','upload',run,branch.merge(commit:{sha:'b'*40}),jobs,false,nil,0,true],
  ]
  failures=0
  cases.each_with_index do |(label,step,run_data,branch_data,jobs_data,auto,fail_kind,expected,published),i|
    marker=File.join(dir,"publish-#{i}")
    env={'GITHUB_REPOSITORY'=>repo,'RUN_ID'=>'123','ALLOW_BRANCH_BUILD'=>'true','AUTOMATIC'=>auto.to_s,
      'STEP_PATH'=>File.join(dir,"#{step}.ps1"),'MOCK_RUN'=>JSON.generate(run_data),'MOCK_BRANCH'=>JSON.generate(branch_data),
      'MOCK_JOBS'=>JSON.generate(jobs_data),'FAIL_COMMAND'=>fail_kind.to_s,'PUBLISH_LOG'=>marker,
      'MICROSOFT_STORE_PRODUCT_ID'=>'9P5HJRNLTNKR','upload_path'=>'dummy.msixupload'}
    out,err,status=Open3.capture3(env,pwsh,'-NoLogo','-NoProfile','-File',File.join(dir,'mock.ps1'))
    success=status.exitstatus==expected && File.exist?(marker)==published
    puts "#{success ? 'PASS' : 'FAIL'} #{label}: exit=#{status.exitstatus} published=#{File.exist?(marker)}"
    puts "stdout=#{out.inspect}\nstderr=#{err.inspect}" unless success
    failures+=1 unless success
  end
  exit 1 unless failures.zero?
end
