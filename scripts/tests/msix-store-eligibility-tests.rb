# SPDX-License-Identifier: GPL-2.0-or-later
# Run the LibreCAD-beta workflow's PowerShell with a read-only mock Store CLI.
require 'json'
require 'open3'
require 'tmpdir'
require 'yaml'

root = File.expand_path('../..', __dir__)
pwsh = ENV.fetch('TEST_PWSH', 'pwsh')
workflow = YAML.load_file(File.join(root, '.github/workflows/msix-store-submit.yml'))
steps = workflow.fetch('jobs').fetch('submit').fetch('steps')
Dir.mktmpdir('beta-store-') do |dir|
  step = steps.find { |s| s['id'] == 'store-eligibility' } or abort 'Missing eligibility step'
  guard = File.join(dir, 'guard.ps1')
  File.write(guard, step.fetch('run'))
  mock = File.join(dir, 'mock.ps1')
  File.write(mock, <<~'PS')
    $ErrorActionPreference = 'Stop'
    function msstore {
      if ($args[1] -ne 'get' -or $args[2] -ne $env:MICROSOFT_STORE_PRODUCT_ID) {
        throw 'Unexpected Store command'
      }
      $global:LASTEXITCODE = if ($env:FAIL_COMMAND -eq $args[0]) { 1 } else { 0 }
      if ($args[0] -eq 'apps') { return $env:MOCK_APP }
      if ($args[0] -eq 'submission') { return $env:MOCK_SUBMISSION }
      throw 'Unexpected msstore invocation'
    }
    & $env:STEP_PATH
  PS

  product = '9BETAEXAMPLE'
  app = {Id: product, PendingApplicationSubmission: nil, LastPublishedApplicationSubmission: {Id: 'published-1'}}
  pending = app.merge(PendingApplicationSubmission: {Id: 'pending-1'})
  active = {id: 'pending-1', status: 'CommitStarted'}
  failed = active.merge(status: 'CommitFailed', statusDetails: {errors: [
    {code: 'InvalidPackage', message: 'private-data'}, {code: "bad\n::warning::private-data"}, {code: 'InvalidPackage'}
  ]})
  published = lambda do |*versions|
    {id: 'published-1', applicationPackages: versions.map { |v| {version: v} }}
  end
  output = File.join(dir, 'output')
  summary = File.join(dir, 'summary')
  failures = 0
  check = lambda do |label, record, sub, expected, replace: false, fail: nil, blocked: false|
    File.write(output, '')
    File.write(summary, '')
    env = {'STEP_PATH' => guard, 'GITHUB_OUTPUT' => output, 'GITHUB_STEP_SUMMARY' => summary,
           'MOCK_APP' => JSON.generate(record), 'MOCK_SUBMISSION' => JSON.generate(sub),
           'MICROSOFT_STORE_PRODUCT_ID' => product, 'REPLACE_PENDING' => replace.to_s,
           'FAIL_COMMAND' => fail.to_s, 'package_version' => '2.2.3610.0'}
    stdout, stderr, status = Open3.capture3(env, pwsh, '-NoProfile', '-File', mock)
    result = File.read(output).strip
    report = File.read(summary)
    # A failed check must never set the upload output, even to false.
    ok = status.exitstatus == (expected.nil? ? 1 : 0) && result == (expected.nil? ? '' : "submit=#{expected}")
    ok &&= [stdout, stderr, report].none? { |s| s.include?('private-data') }
    if blocked || (record == pending && expected == false)
      fields = ["products/#{product}/submissions/pending-1", sub[:status], env['package_version']]
      ok &&= fields.all? { |s| report.include?(s) }
      ok &&= !stdout.include?('::notice::') if blocked
      ok &&= report.scan('InvalidPackage').size == 1 if sub == failed
    end
    failures += 1 unless ok
    puts "#{ok ? 'PASS' : 'FAIL'} #{label} (exit #{status.exitstatus}, output #{result.inspect})"
    puts "stdout=#{stdout.inspect}\nstderr=#{stderr.inspect}\nsummary=#{report.inspect}" unless ok
  end

  %w[PendingCommit CommitStarted PreProcessing Certification PendingPublication Publishing].each do |state|
    check.call(state, pending, active.merge(status: state), false)
  end
  check.call('CommitFailed with filtered error codes', pending, failed, nil, blocked: true)
  %w[PreProcessingFailed CertificationFailed ReleaseFailed PublishFailed Canceled].each do |state|
    check.call(state, pending, active.merge(status: state), nil, blocked: true)
  end
  check.call('pending ID changed', pending, failed.merge(id: 'other'), nil)
  check.call('invalid pending ID', app.merge(PendingApplicationSubmission: {Id: ['pending-1']}), failed, nil)
  check.call('empty pending ID', app.merge(PendingApplicationSubmission: {Id: ''}), {}, nil)
  check.call('missing status', pending, {id: 'pending-1'}, nil)
  check.call('invalid status', pending, active.merge(status: ['CommitStarted']), nil)
  check.call('no status', pending, active.merge(status: 'None'), nil)
  check.call('missing pending field', {Id: product, LastPublishedApplicationSubmission: {Id: 'published-1'}},
             published.call('2.2.3609.0'), nil)
  check.call('wrong product', app.merge(Id: 'WRONG'), published.call('2.2.3609.0'), nil)
  check.call('apps fails', app, {}, nil, fail: 'apps')
  check.call('submission fails', app, published.call('2.2.3609.0'), nil, fail: 'submission')
  check.call('published older', app, published.call('2.2.3609.0'), true)
  check.call('published equal', app, published.call('2.2.3610.0'), false)
  check.call('published newer', app, published.call('2.2.3611.0'), false)
  check.call('mixed published versions', app, published.call('2.2.3609.0', '2.2.3611.0'), false)
  check.call('missing published ID', app.merge(LastPublishedApplicationSubmission: nil), {}, nil)
  check.call('wrong published ID', app, published.call('2.2.3609.0').merge(id: 'wrong'), nil)
  check.call('missing packages', app, published.call, nil)
  check.call('bad version', app, published.call('invalid'), nil)
  check.call('missing version', app, published.call(nil), nil)
  check.call('explicit replacement', pending, failed, true, replace: true)
  check.call('replacement ID changed', pending, failed.merge(id: 'other'), nil, replace: true)
  check.call('replacement ID malformed', pending, failed.merge(id: []), nil, replace: true)
  check.call('replacement missing status', pending, {id: 'pending-1'}, nil, replace: true)
  # The final status read must not disclose unfiltered Store messages either.
  report = steps.find { |s| s['name'] == 'Report the submission' }
  report_path = File.join(dir, 'report.ps1')
  File.write(report_path, report.fetch('run'))
  [[failed, 1], [failed.merge(status: 'CommitStarted'), 0], [failed.merge(status: 'Canceled'), 1]].each do |sub, code|
    File.write(summary, '')
    env = {'STEP_PATH' => report_path, 'MICROSOFT_STORE_PRODUCT_ID' => product,
           'GITHUB_STEP_SUMMARY' => summary, 'MOCK_SUBMISSION' => JSON.generate(sub),
           'NO_COMMIT' => 'false', 'FAIL_COMMAND' => ''}
    stdout, stderr, status = Open3.capture3(env, pwsh, '-NoProfile', '-File', mock)
    text = stdout + stderr + File.read(summary)
    ok = status.exitstatus == code && text.include?(sub[:status]) && !text.include?('private-data')
    ok &&= text.include?('InvalidPackage') if code == 1
    failures += 1 unless ok
    puts "#{ok ? 'PASS' : 'FAIL'} report #{sub[:status]} (exit #{status.exitstatus})"
  end

  config = steps.find { |s| s['name'] == 'Check the Store configuration' }
  config_path = File.join(dir, 'config.ps1')
  File.write(config_path, "$ErrorActionPreference = 'Stop'\n" + config.fetch('run'))
  base_env = {
    'AZURE_AD_TENANT_ID' => '00000000-0000-0000-0000-000000000001',
    'AZURE_AD_APPLICATION_CLIENT_ID' => '00000000-0000-0000-0000-000000000002',
    'AZURE_AD_APPLICATION_SECRET' => 'test-secret', 'SELLER_ID' => 'test-seller',
    'MICROSOFT_STORE_PRODUCT_ID' => product
  }
  [
    ['valid configuration', {}, 0],
    ['missing seller ID', {'SELLER_ID' => ''}, 1],
    ['missing secret', {'AZURE_AD_APPLICATION_SECRET' => ''}, 1],
    ['invalid client ID', {'AZURE_AD_APPLICATION_CLIENT_ID' => 'invalid'}, 1],
    ['invalid product ID', {'MICROSOFT_STORE_PRODUCT_ID' => 'invalid'}, 1]
  ].each do |name, override, expected|
    stdout, stderr, status = Open3.capture3(base_env.merge(override), pwsh, '-NoProfile', '-File', config_path)
    ok = status.exitstatus == expected
    failures += 1 unless ok
    puts "#{ok ? 'PASS' : 'FAIL'} #{name} (exit #{status.exitstatus})"
    puts "stdout=#{stdout.inspect}\nstderr=#{stderr.inspect}" unless ok
  end
  exit 1 unless failures.zero?
end
