const assert = require('node:assert/strict');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {test} = require('node:test');
const {Manifest} = require('release-please');
const {
  versionCheckpoint, openVersionPullRequest, pendingLibVersion, libUpperLimit, updateConsumerBounds,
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

test('a pending version is available even when Release Please leaves the PR unchanged', async () => {
  const headBranchName = 'release-please--branches--dev';
  const github = {
    async *pullRequestIterator(branch, status) {
      assert.equal(branch, 'dev');
      assert.equal(status, 'OPEN');
      yield {headBranchName: 'ordinary', labels: ['autorelease: pending']};
      yield {headBranchName, labels: []};
      yield {headBranchName, labels: ['autorelease: pending']};
    },
    async getFileContentsOnBranch(file, branch) {
      assert.equal(file, 'VERSION');
      assert.equal(branch, headBranchName);
      return {parsedContent: '0.2.0\n'};
    },
  };
  assert.equal(await pendingLibVersion(github), '0.2.0');
  assert.equal(await pendingLibVersion({async *pullRequestIterator() {}}), undefined);
});

test('the exclusive upper limit increments only the patch component', () => {
  for (const [version, upperLimit] of Object.entries({
    '0.1.1': '0.1.2',
    '0.2.0': '0.2.1',
    '0.2.1': '0.2.2',
    '0.3.0': '0.3.1',
    '1.0.0': '1.0.1',
  })) {
    assert.equal(libUpperLimit(version), upperLimit);
  }
  assert.throws(() => libUpperLimit('0.2.0.r5.gabc123'), /Expected a stable NytheraLib version/);
});

function consumerApi() {
  const repositories = new Map([
    ['Nythera-Dev/Nythera-Files', {minimum: '0.1.1', sha: 'f'.repeat(40)}],
    ['Nythera-Dev/Nythera-Shell', {minimum: '0.1.0', sha: 'a'.repeat(40)}],
  ]);
  const commits = [];
  for (const entry of repositories.values()) {
    const {minimum} = entry;
    entry.push = true;
    entry.files = {
      'meson.build': "nythera_lib_dep = dependency('nythera-lib', method: 'pkg-config',\n" +
        `  version: ['>=${minimum}', '<0.2.0'], static: false, allow_fallback: false)\n` +
        "other_dep = dependency('other', version: '<0.2.0')\n",
      'packaging/arch/PKGBUILD': `depends=('nythera-lib>=${minimum}' 'nythera-lib<0.2.0' libnythera_lib.so)\n`,
      'packaging/aur/PKGBUILD': `depends=('nythera-lib-git>=${minimum}' 'nythera-lib-git<0.2.0' libnythera_lib.so)\n` +
        'pkgver=0.2.0.r100.gabc123\n',
    };
  }
  function api(endpoint, payload) {
    if (endpoint === 'graphql') {
      const {branch, expectedHeadOid, fileChanges, message} = payload.variables.input;
      const entry = repositories.get(branch.repositoryNameWithOwner);
      assert.equal(branch.branchName, 'dev');
      assert.equal(expectedHeadOid, entry.sha);
      assert.match(message.headline, /^chore\(deps\): .*<0\.2\.1$/);
      const files = Object.fromEntries(fileChanges.additions.map(({path, contents}) => [
        path, Buffer.from(contents, 'base64').toString('utf8'),
      ]));
      commits.push({repository: branch.repositoryNameWithOwner, files});
      Object.assign(entry.files, files);
      return {data: {createCommitOnBranch: {commit: {oid: entry.sha}}}};
    }
    const [, owner, repo, ...rest] = endpoint.split('/');
    const entry = repositories.get(`${owner}/${repo}`);
    const route = rest.join('/');
    if (!route) return {permissions: {push: entry.push}};
    if (route === 'git/ref/heads/dev') return {object: {sha: entry.sha}};
    const [, file, ref] = /^contents\/(.+)\?ref=(.+)$/.exec(route);
    assert.equal(ref, entry.sha);
    return {content: Buffer.from(entry.files[file]).toString('base64')};
  }
  return {api, commits, repositories};
}

test('each consumer gets one atomic update that preserves all other declaration content', () => {
  const {api, commits, repositories} = consumerApi();
  const originals = new Map([...repositories].map(([repo, {files}]) => [repo, {...files}]));
  updateConsumerBounds('0.2.0', api);
  assert.equal(commits.length, 2);
  for (const {repository, files} of commits) {
    const original = originals.get(repository);
    assert.deepEqual(files, Object.fromEntries(Object.entries(original).map(([file, contents]) => [
      file, contents.replace('<0.2.0', '<0.2.1'),
    ])));
  }
  updateConsumerBounds('0.2.0', api);
  assert.equal(commits.length, 2);
  // A higher existing upper limit is never downgraded.
  updateConsumerBounds('0.1.5', api);
  assert.equal(commits.length, 2);
});

test('missing access or an unexpected dependency declaration fails before either commit', () => {
  const {api, commits, repositories} = consumerApi();
  const shell = repositories.get('Nythera-Dev/Nythera-Shell');
  shell.push = false;
  assert.throws(() => updateConsumerBounds('0.2.0', api), /NYTHERA_RELEASE_TOKEN needs push access.*Nythera-Shell/);
  shell.push = true;
  shell.files['packaging/aur/PKGBUILD'] += "'nythera-lib-git<0.2.0'\n";
  assert.throws(() => updateConsumerBounds('0.2.0', api), /Expected one .* packaging\/aur\/PKGBUILD/);
  assert.equal(commits.length, 0);
});
