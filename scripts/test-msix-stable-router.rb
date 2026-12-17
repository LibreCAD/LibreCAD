#!/usr/bin/env ruby
# SPDX-License-Identifier: GPL-2.0-or-later
require 'json'
require 'open3'
require 'tmpdir'
require 'yaml'

root = File.expand_path('..', __dir__)
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-stable-router.yml'))
script = workflow.fetch('jobs').fetch('select').fetch('steps').first.fetch('run')
head = 'a' * 40
run = {id: 123, path: '.github/workflows/build-all.yml', event: 'push', head_branch: '2.2.1',
       head_repository: {full_name: 'LibreCAD/LibreCAD'}, head_sha: head,
       status: 'completed', conclusion: 'success'}
jobs = {jobs: [{name: 'PackageWindowsMsix', conclusion: 'success'}]}

Dir.mktmpdir('stable-store-router-') do |dir|
  gh = File.join(dir, 'gh')
  File.write(gh, <<~'MOCK')
    #!/usr/bin/env ruby
    require 'json'
    File.write(ENV.fetch('GH_MARKER'), '') if ENV['OPERATION'] == 'inspect'
    abort 'unexpected gh call' unless ARGV[0] == 'api'
    endpoint = ARGV.last
    abort 'simulated GitHub API failure' if endpoint.include?(ENV.fetch('FAIL_ENDPOINT', '\0'))
    data = case endpoint
           when %r{/branches/2\.2\.1$} then ENV.fetch('BRANCH_JSON')
           when %r{/workflows/build-all\.yml/runs\?} then ENV.fetch('RUNS_JSON')
           when %r{/actions/runs/\d+/jobs\?} then ENV.fetch('JOBS_JSON')
           when %r{/actions/runs/\d+/artifacts\?} then ENV.fetch('ARTIFACTS_JSON')
           when %r{/actions/runs/\d+$} then ENV.fetch('RUN_JSON')
           else abort "unexpected API endpoint: #{endpoint}"
           end
    puts data
  MOCK
  File.chmod(0o755, gh)
  log = File.join(dir, 'dispatch.json')
  marker = File.join(dir, 'inspected-build')
  defaults = {
    'PATH' => "#{dir}:#{ENV.fetch('PATH')}", 'GITHUB_REPOSITORY' => 'LibreCAD/LibreCAD',
    'EVENT_NAME' => 'workflow_run', 'EVENT_RUN_ID' => '123', 'GITHUB_OUTPUT' => log,
    'OPERATION' => '', 'SUBMISSION_ID' => '', 'EXPECTED_SHA256' => '', 'GH_MARKER' => marker,
    'GITHUB_STEP_SUMMARY' => File.join(dir, 'summary'),
    'BRANCH_JSON' => JSON.dump(commit: {sha: head}), 'RUNS_JSON' => JSON.dump(workflow_runs: [run]),
    'RUN_JSON' => JSON.dump(run), 'JOBS_JSON' => JSON.dump(jobs),
    'ARTIFACTS_JSON' => JSON.dump([{artifacts: [{name: 'winMsixBundle', expired: false}]}])
  }
  cases = [
    ['current push', {}, true, true],
    ['scheduled retry', {'EVENT_NAME' => 'schedule'}, true, true],
    ['no current build', {'EVENT_NAME' => 'schedule', 'RUNS_JSON' => JSON.dump(workflow_runs: [])}, true, false],
    ['superseded commit', {'RUN_JSON' => JSON.dump(run.merge(head_sha: 'b' * 40))}, true, false],
    ['fork', {'RUN_JSON' => JSON.dump(run.merge(head_repository: {full_name: 'fork/LibreCAD'}))}, true, false],
    ['wrong workflow', {'RUN_JSON' => JSON.dump(run.merge(path: '.github/workflows/build-all.yml.bad'))}, true, false],
    ['pull request', {'RUN_JSON' => JSON.dump(run.merge(event: 'pull_request'))}, true, false],
    ['tag', {'RUN_JSON' => JSON.dump(run.merge(head_branch: 'v2.2.1.1'))}, true, false],
    ['failed build', {'RUN_JSON' => JSON.dump(run.merge(conclusion: 'failure'))}, true, false],
    ['missing package', {'JOBS_JSON' => JSON.dump(jobs: [])}, true, false],
    ['missing artifact', {'ARTIFACTS_JSON' => JSON.dump([{artifacts: []}])}, true, false],
    ['expired artifact', {'ARTIFACTS_JSON' => JSON.dump([{artifacts: [{name: 'winMsixBundle', expired: true}]}])}, true, false],
    ['artifact on later page', {'ARTIFACTS_JSON' => JSON.dump([{artifacts: []}, {artifacts: [{name: 'winMsixBundle', expired: false}]}])}, true, true],
    ['artifact API failure', {'FAIL_ENDPOINT' => '/artifacts?'}, false, false],
    ['invalid run ID', {'EVENT_RUN_ID' => 'x'}, false, false],
    ['GitHub API failure', {'FAIL_ENDPOINT' => '/branches/'}, false, false]
  ]
  dispatch = {'EVENT_NAME' => 'workflow_dispatch', 'SUBMISSION_ID' => '1152921505702705672'}
  inspect = dispatch.merge('OPERATION' => 'inspect', 'EVENT_RUN_ID' => '')
  replace = dispatch.merge('OPERATION' => 'replace_failed', 'EXPECTED_SHA256' => 'ab' * 32)
  # A skipped push build must fail an explicit replacement request.
  cases += cases.filter_map do |label, override, _, dispatched|
    next if dispatched || override.key?('EVENT_NAME')
    ["replace: #{label}", replace.merge(override), false, false]
  end
  cases += [
    ['inspect without a build', inspect, true, false],
    ['inspect without submission ID', inspect.merge('SUBMISSION_ID' => ''), false, false],
    ['replace current build', replace, true, true],
    ['unknown operation', replace.merge('OPERATION' => 'replace'), false, false],
    ['invalid submission ID', replace.merge('SUBMISSION_ID' => '123x'), false, false],
    ['missing build ID', replace.merge('EVENT_RUN_ID' => ''), false, false],
    ['short digest', replace.merge('EXPECTED_SHA256' => 'a' * 63), false, false],
    ['invalid digest', replace.merge('EXPECTED_SHA256' => 'z' * 64), false, false]
  ]
  cases.each do |label, override, success, dispatched|
    File.write(log, '')
    output, error, status = Open3.capture3(defaults.merge(override), 'bash', '-euo', 'pipefail', '-c', script)
    result = File.read(log)
    abort "#{label}: inspect contacted GitHub" if File.exist?(marker)
    unless status.exitstatus == (success ? 0 : 1) && result == (dispatched ? "run_id=123\n" : '')
      abort "#{label}: unexpected result #{result.inspect} (exit #{status.exitstatus}): #{output}\n#{error}"
    end
    if ['missing artifact', 'expired artifact'].include?(label)
      abort "#{label}: missing rebuild warning" unless output.include?('rebuild the current 2.2.1 head')
    end
    puts "PASS: #{label}"
  end
end
