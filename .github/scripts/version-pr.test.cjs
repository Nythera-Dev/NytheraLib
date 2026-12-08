const assert = require('node:assert/strict');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {test} = require('node:test');
const {Manifest} = require('release-please');
const {
  versionCheckpoint, openVersionPullRequest,
} = require('./version-pr.cjs');

test('the newest merged VERSION change is the checkpoint, with the bootstrap as fallback', t => {
  const source = fs.mkdtempSync(path.join(os.tmpdir(), 'nythera-version-'));
  t.after(() => fs.rmSync(source, {recursive: true}));
  const bootstrap = 'a'.repeat(40);
  const checkpoint = 'b'.repeat(40);
  fs.writeFileSync(path.join(source, 'VERSION'), '0.1.1\n');
  fs.writeFileSync(path.join(source, '.release-please-manifest.json'), '{".":"0.1.1"}');
  fs.writeFileSync(path.join(source, 'release-please-config.json'), JSON.stringify({'bootstrap-sha': bootstrap}));
  const git = t.mock.method(childProcess, 'execFileSync', () => '');
  assert.deepEqual(versionCheckpoint(source), {checkpoint: bootstrap, recordedVersions: []});
  git.mock.mockImplementation((_, args) => args.includes('log') ? `${checkpoint}\n` : '');
  assert.deepEqual(versionCheckpoint(source), {checkpoint, recordedVersions: [checkpoint]});
});

test('retire only merged version PRs recorded in dev history and open PRs without tags', async t => {
  const pending = 'autorelease: pending';
  const checkpoint = 'a'.repeat(40);
  const removed = [];
  const github = {
    async *pullRequestIterator(branch, status) {
      assert.equal(branch, 'dev');
      assert.equal(status, 'MERGED');
      yield {number: 1, sha: checkpoint, headBranchName: 'ordinary', labels: [pending]};
      yield {number: 2, sha: checkpoint, headBranchName: 'release-please--branches--dev', labels: [pending]};
      yield {number: 3, sha: 'b'.repeat(40), headBranchName: 'release-please--branches--dev', labels: [pending]};
    },
    async removeIssueLabels(labels, number) {
      removed.push({labels, number});
    }
  };
  const createPullRequests = t.mock.fn(async () => []);
  t.mock.method(Manifest, 'fromManifest', async (client, branch, _, __, options) => {
    assert.equal(client, github);
    assert.equal(branch, 'dev');
    assert.deepEqual(options, {lastReleaseSha: checkpoint});
    return {createPullRequests};
  });
  await openVersionPullRequest(github, {checkpoint, recordedVersions: [checkpoint]});
  assert.deepEqual(removed, [{labels: [pending], number: 2}]);
  assert.equal(createPullRequests.mock.callCount(), 1);
});

test('the real Release Please planner excludes commits before an untagged version PR', async () => {
  const config = JSON.parse(fs.readFileSync(path.resolve(__dirname, '../../release-please-config.json'), 'utf8'));
  const checkpoint = 'a'.repeat(40);
  const older = {sha: 'b'.repeat(40), message: 'feat: already included', files: ['src/old.cpp']};
  const newer = {sha: 'c'.repeat(40), message: 'fix: new bug fix', files: ['src/new.cpp']};
  const labelled = {
    number: 1,
    sha: checkpoint,
    headBranchName: 'release-please--branches--dev',
    labels: ['autorelease: pending'],
    body: ''
  };
  const opened = [];
  const github = {
    repository: {owner: 'Nythera-Dev', repo: 'NytheraLib'},
    async getFileJson(file, branch) {
      assert.equal(branch, 'dev');
      return file === 'release-please-config.json' ? config : {'.': '0.1.1'};
    },
    async *releaseIterator() {},
    async *tagIterator() {},
    async *mergeCommitIterator() {
      yield newer;
      yield {sha: checkpoint, message: 'chore: release 0.1.1', files: ['VERSION']};
      yield older;
    },
    async *pullRequestIterator(_, status) {
      if (status === 'MERGED') yield labelled;
    },
    async removeIssueLabels(labels, number) {
      assert.equal(number, labelled.number);
      assert.deepEqual(labels, labelled.labels);
      labelled.labels = [];
    },
    async createPullRequest(pr, branch, _, updates) {
      assert.equal(branch, 'dev');
      opened.push({pr, updates});
      return pr;
    },
  };
  await openVersionPullRequest(github, {checkpoint, recordedVersions: [checkpoint]});
  assert.equal(opened.length, 1);
  assert.match(opened[0].pr.headBranchName, /^release-please--branches--dev/);
  assert.equal(opened[0].updates.find(update => update.path === 'VERSION').updater.updateContent('0.1.1').trim(), '0.1.2');
});
