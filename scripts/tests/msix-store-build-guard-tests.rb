# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the stable submission's PowerShell with mocked GitHub data and local WACK reports.
require 'json'
require 'open3'
require 'tmpdir'
require 'yaml'

root = File.expand_path('../..', __dir__)
pwsh = ENV.fetch('TEST_PWSH', 'pwsh')
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-store-submit.yml'))
steps = workflow.fetch('jobs').fetch('submit').fetch('steps')
Dir.mktmpdir('store-guard-') do |dir|
  {'build' => 'Check the build run', 'recheck' => 'Recheck the stable branch', 'config' => 'Check the Store configuration',
   'wack' => 'Check the App Certification Kit report'}.each do |key, name|
    step = steps.find { |s| s['name'] == name } or abort "Missing workflow step #{name}"
    File.write(File.join(dir, "#{key}.ps1"), step.fetch('run'))
  end
  File.write(File.join(dir, 'mock.ps1'), <<~'PS')
    $ErrorActionPreference = 'Stop'
    function gh {
      if ($args[0] -ne 'api') { throw 'Unexpected GitHub command' }
      $repo = "repos/$env:GITHUB_REPOSITORY"
      $kind = switch ($args[1]) {
        "$repo/actions/runs/$env:RUN_ID" { 'RUN' }
        "$repo/actions/runs/$env:RUN_ID/jobs?per_page=100" { 'JOBS' }
        "$repo/branches/2.2.1" { 'BRANCH' }
        "$repo/git/ref/tags/v2.2.1.6" { 'REF' }
        "$repo/git/tags/$('b' * 40)" { 'TAG' }
        default { throw "Unexpected endpoint $($args[1])" }
      }
      $global:LASTEXITCODE = if ($kind -eq $env:FAIL_COMMAND) { 1 } else { 0 }
      [Environment]::GetEnvironmentVariable("MOCK_$kind")
    }
    & $env:STEP_PATH
  PS
  failures = 0
  check = lambda do |label, step, env, expected|
    env = env.merge('STEP_PATH' => File.join(dir, "#{step}.ps1"))
    out, err, status = Open3.capture3(env, pwsh, '-NoLogo', '-NoProfile', '-File', File.join(dir, 'mock.ps1'), chdir: dir)
    ok = status.exitstatus == expected
    puts "#{ok ? 'PASS' : 'FAIL'} #{label} (exit #{status.exitstatus})"
    puts "stdout=#{out.inspect}\nstderr=#{err.inspect}" unless ok
    failures += 1 unless ok
  end

  repo = 'LibreCAD/LibreCAD'
  sha = 'a' * 40
  run = {id: 123, path: '.github/workflows/build-all.yml', event: 'push', head_branch: '2.2.1',
         head_repository: {full_name: repo}, head_sha: sha, status: 'completed', conclusion: 'success'}
  pushing = run.merge(status: 'in_progress', conclusion: nil)
  package = {name: 'PackageWindowsMsix', conclusion: 'success'}
  assets = {name: 'UpdateAssets', conclusion: 'success'}
  jobs = [package, assets]
  store_failure = {name: 'SubmitStable / submit', conclusion: 'failure'}
  commit = {object: {type: 'commit', sha: sha}}
  annotation = {object: {type: 'tag', sha: 'b' * 40}}
  manual = {'GITHUB_EVENT_NAME' => 'workflow_dispatch', 'OPERATION' => 'submit', 'ALLOW_BRANCH_BUILD' => 'true'}
  automatic = {'GITHUB_EVENT_NAME' => 'push', 'OPERATION' => 'automatic', 'GITHUB_RUN_ID' => '123'}
  replace = manual.merge('OPERATION' => 'replace_failed', 'ALLOW_BRANCH_BUILD' => 'false')
  tag = manual.merge('ALLOW_BRANCH_BUILD' => 'false')
  release = run.merge(head_branch: 'v2.2.1.6')
  build = lambda do |label, mode, expected, record: run, checks: jobs, head: sha, ref: commit, peeled: commit, fail: nil|
    env = {'GITHUB_REPOSITORY' => repo, 'GITHUB_REF' => 'refs/heads/2.2.1', 'GITHUB_SHA' => sha,
           'GITHUB_RUN_ID' => '456', 'RUN_ID' => '123', 'FAIL_COMMAND' => fail.to_s,
           'MOCK_RUN' => JSON.generate(record), 'MOCK_BRANCH' => JSON.generate(commit: {sha: head}),
           'MOCK_JOBS' => JSON.generate(jobs: checks), 'MOCK_REF' => JSON.generate(ref),
           'MOCK_TAG' => JSON.generate(peeled)}
    check.call(label, 'build', env.merge(mode), expected)
  end

  build.call('manual branch build', manual, 0)
  build.call('manual branch needs opt-in', tag, 1)
  build.call('manual unfinished run', manual, 1, record: pushing)
  build.call('manual failed build', manual, 1, record: run.merge(conclusion: 'failure'))
  build.call('retry after Store failure', manual, 0, record: run.merge(conclusion: 'failure'), checks: jobs + [store_failure])
  build.call('retry after asset failure', manual, 1, record: run.merge(conclusion: 'failure'),
             checks: [package, assets.merge(conclusion: 'failure'), store_failure])
  build.call('replacement uses branch', replace, 0)
  build.call('replacement rejects stale branch', replace, 1, head: 'b' * 40)
  build.call('wrong run ID', manual, 1, record: run.merge(id: 124))
  build.call('pull request artifact', manual, 1, record: run.merge(event: 'pull_request'))
  build.call('fork artifact', manual, 1, record: run.merge(head_repository: {full_name: 'other/repo'}))
  build.call('wrong workflow', manual, 1, record: run.merge(path: run[:path] + '.bad'))
  build.call('wrong branch', manual, 1, record: run.merge(head_branch: 'master'))
  build.call('moved branch', manual, 1, head: 'b' * 40)
  build.call('malformed SHA', manual, 1, record: run.merge(head_sha: 'a'), head: 'a')
  build.call('missing MSIX job', manual, 1, checks: [assets])
  build.call('failed MSIX job', manual, 1, checks: [package.merge(conclusion: 'failure'), assets])
  %w[RUN JOBS BRANCH].each { |api| build.call("failed #{api} lookup", manual, 1, fail: api) }

  build.call('current push', automatic, 0, record: pushing)
  build.call('unrelated push run', automatic.merge('GITHUB_RUN_ID' => '999'), 1, record: pushing)
  build.call('wrong push SHA', automatic.merge('GITHUB_SHA' => 'b' * 40), 1, record: pushing)
  build.call('superseded push', automatic, 1, record: pushing, head: 'b' * 40)
  build.call('push without assets', automatic, 1, record: pushing, checks: [package])
  build.call('push without MSIX', automatic, 1, record: pushing, checks: [assets])
  build.call('push failed assets', automatic, 1, record: pushing, checks: [package, assets.merge(conclusion: 'failure')])

  build.call('lightweight tag', tag, 0, record: release, checks: [package])
  build.call('annotated tag', tag, 0, record: release, checks: [package], ref: annotation)
  build.call('moved tag', tag, 1, record: release, ref: {object: {type: 'commit', sha: 'b' * 40}})
  build.call('tag points to tree', tag, 1, record: release, ref: {object: {type: 'tree', sha: sha}})
  build.call('peeled tag moved', tag, 1, record: release, ref: annotation, peeled: {object: {type: 'commit', sha: 'c' * 40}})
  build.call('peeled tag not commit', tag, 1, record: release, ref: annotation, peeled: {object: {type: 'tag', sha: sha}})
  build.call('tag lookup failed', tag, 1, record: release, fail: 'REF')
  build.call('peel failed', tag, 1, record: release, ref: annotation, fail: 'TAG')
  build.call('replacement rejects tag', replace, 1, record: release)
  build.call('automatic rejects tag', automatic, 1, record: pushing.merge(head_branch: release[:head_branch]))

  # Regression for the first failed stable commit. Its old exception both
  # admitted a stale artifact and rejected the latest Store-only failure.
  recovery = replace.merge('SUBMISSION_ID' => '1152921505702705672')
  current = recovery.merge('RUN_ID' => '50219817645',
                           'EXPECTED_SHA256' => '00b9e08b4274dbe18dcadbf7f9321ea179c5e582b555f2e9343495b27a3b1e61')
  latest = run.merge(id: 50219817645, conclusion: 'failure')
  build.call('recover with current build after Store failure', current, 0, record: latest, checks: jobs + [store_failure])
  build.call('recovery rejects another failed job', current, 1, record: latest,
             checks: jobs + [store_failure, {name: 'BuildWindows', conclusion: 'failure'}])
  previous = run.merge(id: 49664899364, head_sha: 'f019515ed98e28f5f9b1439c2495cdb946eb8a9c')
  stale = recovery.merge('RUN_ID' => '49664899364',
                         'EXPECTED_SHA256' => 'd866ac2e867a9805dc028282cedb3b35bd639bb7ab57324ef6054875839f1e4f')
  build.call('reject formerly pinned stale recovery', stale, 1, record: previous)

  head_env = {'GITHUB_REPOSITORY' => repo, 'GITHUB_SHA' => sha,
              'MOCK_BRANCH' => JSON.generate(commit: {sha: sha})}
  check.call('current stable checkout', 'recheck', head_env, 0)
  check.call('moved during download', 'recheck', head_env.merge('GITHUB_SHA' => 'b' * 40), 1)
  check.call('failed final head check', 'recheck', head_env.merge('FAIL_COMMAND' => 'BRANCH'), 1)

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
    check.call(name, 'config', config.merge(override), expected)
  end

  wack = {'IDENTITY_NAME' => 'LibreCAD.LibreCAD', 'package_version' => '2.2.3610.0', 'IGNORE_WACK' => 'false'}
  check.call('automatic allows missing WACK', 'wack', wack.merge(automatic), 0)
  check.call('replacement requires WACK', 'wack', wack.merge(replace), 1)
  Dir.mkdir(File.join(dir, 'wack'))
  report = <<~XML
    <REPORT APP_NAME="LibreCAD.LibreCAD" APP_VERSION="2.2.3610.0" PARTIAL_RUN="FALSE" OVERALL_RESULT="PASS">
      <TEST NAME="Mock" OPTIONAL="FALSE"><RESULT>PASS</RESULT></TEST>
    </REPORT>
  XML
  failed = report.sub('>PASS<', '>FAIL<').sub('RESULT="PASS"', 'RESULT="WARNING"')
  [
    ['passes', report, 0],
    ['accepts WACK CDATA', report.sub('>PASS<', '><![CDATA[PASS]]><'), 0],
    ['rejects a required CDATA failure', failed.sub('>FAIL<', '><![CDATA[FAIL]]><'), 1],
    ['allows an optional failure', failed.sub('OPTIONAL="FALSE"', 'OPTIONAL="TRUE"'), 0],
    ['rejects a required failure', failed, 1],
    ['rejects lowercase failure', failed.sub('>FAIL<', '> fail <'), 1],
    ['rejects malformed XML', '<REPORT>', 1],
    ['rejects a partial report', report.sub('PARTIAL_RUN="FALSE"', 'PARTIAL_RUN="TRUE"'), 1],
    ['rejects another version', report.sub('2.2.3610.0', '2.2.3609.0'), 1],
    ['rejects another app', report.sub('LibreCAD.LibreCAD', 'LibreCAD.Beta'), 1],
    ['rejects an unknown result', report.sub('>PASS<', '>UNKNOWN<'), 1],
    ['manual failure', failed, 1, manual],
    ['manual override', failed, 0, manual, 'true'],
    ['automatic cannot override', failed, 1, automatic, 'true'],
    ['replacement cannot override', failed, 1, replace, 'true']
  ].each do |label, xml, expected, mode, override|
    File.write(File.join(dir, 'wack', 'wack-report.xml'), xml)
    check.call("WACK #{label}", 'wack', wack.merge(mode || replace, 'IGNORE_WACK' => override || 'false'), expected)
  end
  exit 1 unless failures.zero?
end
