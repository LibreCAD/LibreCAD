#!/usr/bin/env ruby
# SPDX-License-Identifier: GPL-2.0-or-later
require 'json'
require 'open3'
require 'tmpdir'
require 'yaml'

root = File.expand_path('..', __dir__)
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-stable-router.yml'))
script = workflow.fetch('jobs').fetch('queue').fetch('steps').first.fetch('run')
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
    if ARGV[0] == 'workflow'
      File.write(ENV.fetch('DISPATCH_LOG'), JSON.dump(ARGV))
      exit 0
    end
    abort 'unexpected gh call' unless ARGV[0] == 'api'
    endpoint = ARGV.fetch(1)
    abort 'simulated GitHub API failure' if endpoint.include?(ENV.fetch('FAIL_ENDPOINT', '\0'))
    data = case endpoint
           when %r{/branches/2\.2\.1$} then ENV.fetch('BRANCH_JSON')
           when %r{/workflows/build-all\.yml/runs\?} then ENV.fetch('RUNS_JSON')
           when %r{/actions/runs/\d+/jobs\?} then ENV.fetch('JOBS_JSON')
           when %r{/actions/runs/\d+$} then ENV.fetch('RUN_JSON')
           else abort "unexpected API endpoint: #{endpoint}"
           end
    puts data
  MOCK
  File.chmod(0o755, gh)
  log = File.join(dir, 'dispatch.json')
  defaults = {
    'PATH' => "#{dir}:#{ENV.fetch('PATH')}", 'GITHUB_REPOSITORY' => 'LibreCAD/LibreCAD',
    'EVENT_NAME' => 'workflow_run', 'EVENT_RUN_ID' => '123', 'DISPATCH_LOG' => log,
    'BRANCH_JSON' => JSON.dump(commit: {sha: head}), 'RUNS_JSON' => JSON.dump(workflow_runs: [run]),
    'RUN_JSON' => JSON.dump(run), 'JOBS_JSON' => JSON.dump(jobs)
  }
  cases = [
    ['current push', {}, true, true],
    ['scheduled retry', {'EVENT_NAME' => 'schedule'}, true, true],
    ['no current build', {'EVENT_NAME' => 'schedule', 'RUNS_JSON' => JSON.dump(workflow_runs: [])}, true, false],
    ['superseded commit', {'RUN_JSON' => JSON.dump(run.merge(head_sha: 'b' * 40))}, true, false],
    ['fork', {'RUN_JSON' => JSON.dump(run.merge(head_repository: {full_name: 'fork/LibreCAD'}))}, true, false],
    ['pull request', {'RUN_JSON' => JSON.dump(run.merge(event: 'pull_request'))}, true, false],
    ['tag', {'RUN_JSON' => JSON.dump(run.merge(head_branch: 'v2.2.1.1'))}, true, false],
    ['failed build', {'RUN_JSON' => JSON.dump(run.merge(conclusion: 'failure'))}, true, false],
    ['missing package', {'JOBS_JSON' => JSON.dump(jobs: [])}, true, false],
    ['invalid run ID', {'EVENT_RUN_ID' => 'x'}, false, false],
    ['GitHub API failure', {'FAIL_ENDPOINT' => '/branches/'}, false, false]
  ]
  cases.each do |label, override, success, dispatched|
    File.delete(log) if File.exist?(log)
    output, error, status = Open3.capture3(defaults.merge(override), 'bash', '-euo', 'pipefail', '-c', script)
    abort "#{label}: unexpected result: #{output}\n#{error}" unless status.success? == success && File.exist?(log) == dispatched
    if dispatched
      args = JSON.parse(File.read(log))
      expected = ['workflow', 'run', 'msix-store-submit.yml', '--repo', 'LibreCAD/LibreCAD', '--ref', '2.2.1',
                  '-f', 'run_id=123', '-f', 'allow_branch_build=true', '-f', 'automatic=true',
                  '-f', 'no_commit=false', '-f', 'replace_pending=false', '-f', 'ignore_wack=false']
      abort "#{label}: wrong dispatch: #{args.inspect}" unless args == expected
    end
    puts "PASS: #{label}"
  end
end
