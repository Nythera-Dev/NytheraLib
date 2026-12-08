const childProcess = require('node:child_process');
const {readFileSync} = require('node:fs');
const {resolve} = require('node:path');
const {GitHub, Manifest} = require('release-please');

const libRepository = 'Nythera-Dev/NytheraLib';
const consumers = ['Nythera-Dev/Nythera-Files', 'Nythera-Dev/Nythera-Shell'];
const pending = 'autorelease: pending';
const versionBranch = /^release-please--branches--dev(?:--components--.+)?$/;
const stableVersion = /(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)/;
const dependencyBounds = {
  'meson.build': new RegExp(`(dependency\\('nythera-lib',\\s*method: 'pkg-config',\\s*version: \\[\s*'>=${stableVersion.source}',\\s*'<)${stableVersion.source}(?='\\s*\\])`, 'g'),
  'packaging/arch/PKGBUILD': new RegExp(`('nythera-lib<)${stableVersion.source}(?=')`, 'g'),
  'packaging/aur/PKGBUILD': new RegExp(`('nythera-lib-git<)${stableVersion.source}(?=')`, 'g'),
};

function compareSemver(left, right) {
  const a = left.split('.').map(Number);
  const b = right.split('.').map(Number);
  for (let i = 0; i < 3; i += 1) {
    if (a[i] !== b[i]) return a[i] - b[i];
  }
  return 0;
}

function libUpperLimit(version) {
  if (!new RegExp(`^${stableVersion.source}$`).test(version)) {
    throw new Error(`Expected a stable NytheraLib version, got ${version}`);
  }
  const [major, minor, patch] = version.split('.');
  return `${major}.${minor}.${BigInt(patch) + 1n}`;
}

function updateDependencyBound(file, contents, upperLimit) {
  const pattern = dependencyBounds[file];
  const matches = [...contents.matchAll(pattern)];
  if (matches.length !== 1) {
    throw new Error(`Expected one NytheraLib upper dependency limit in ${file}`);
  }
  return contents.replace(pattern, (full, prefix) => {
    const current = full.slice(prefix.length);
    return compareSemver(current, upperLimit) >= 0 ? full : `${prefix}${upperLimit}`;
  });
}

function versionCheckpoint(source) {
  const git = (...args) => childProcess.execFileSync('git', ['-C', source, ...args], {encoding: 'utf8'}).trim();
  const json = name => JSON.parse(readFileSync(resolve(source, name), 'utf8'));
  const bootstrap = json('release-please-config.json')['bootstrap-sha'];
  const manifestVersion = json('.release-please-manifest.json')['.'];
  if (readFileSync(resolve(source, 'VERSION'), 'utf8').trim() !== manifestVersion) {
    throw new Error('VERSION and the Release Please manifest must agree before opening version PRs');
  }
  if (!/^[a-f0-9]{40}$/.test(bootstrap)) {
    throw new Error('Release Please requires a full bootstrap commit SHA');
  }
  git('merge-base', '--is-ancestor', bootstrap, 'HEAD');
  const versionChanges = git('log', '--first-parent', '--format=%H', `${bootstrap}..HEAD`, '--', 'VERSION');
  const recordedVersions = versionChanges ? versionChanges.split('\n') : [];
  return {checkpoint: recordedVersions[0] || bootstrap, recordedVersions};
}

async function openVersionPullRequest(github, {checkpoint, recordedVersions}) {
  // Keep pending labels on open PRs so Release Please can update them. Retire
  // the pending label on the merged version PR once its VERSION is on dev.
  for await (const pr of github.pullRequestIterator('dev', 'MERGED', 200, false)) {
    if (recordedVersions.includes(pr.sha) && pr.labels.includes(pending) &&
        versionBranch.test(pr.headBranchName)) {
      await github.removeIssueLabels([pending], pr.number);
    }
  }

  // The merged VERSION is the baseline. No tag or GitHub Release is required.
  const manifest = await Manifest.fromManifest(github, 'dev', undefined, undefined, {lastReleaseSha: checkpoint});
  await manifest.createPullRequests();
}

async function pendingLibVersion(github) {
  // An unchanged pending PR is omitted from createPullRequests()'s result.
  for await (const pr of github.pullRequestIterator('dev', 'OPEN', undefined, false)) {
    if (versionBranch.test(pr.headBranchName) && pr.labels.includes(pending)) {
      const file = await github.getFileContentsOnBranch('VERSION', pr.headBranchName);
      return file.parsedContent.trim();
    }
  }
}

function updateConsumerBounds(version, api) {
  const upperLimit = libUpperLimit(version);
  const updates = consumers.map(repository => {
    if (!api(`repos/${repository}`).permissions?.push) {
      throw new Error(`NYTHERA_RELEASE_TOKEN needs push access to ${repository}`);
    }
    const {object: {sha}} = api(`repos/${repository}/git/ref/heads/dev`);
    const additions = [];
    for (const path of Object.keys(dependencyBounds)) {
      const file = api(`repos/${repository}/contents/${path}?ref=${sha}`);
      const original = Buffer.from(file.content, 'base64').toString('utf8');
      const updated = updateDependencyBound(path, original, upperLimit);
      if (updated !== original) {
        additions.push({path, contents: Buffer.from(updated).toString('base64')});
      }
    }
    return {repository, sha, additions};
  });

  for (const {repository, sha, additions} of updates) {
    if (additions.length === 0) {
      console.log(`${repository} dev already uses NytheraLib <${upperLimit}`);
      continue;
    }
    // Commit all declarations together and reject concurrent moves of dev.
    const result = api('graphql', {
      query: `mutation ($input: CreateCommitOnBranchInput!) {
        createCommitOnBranch(input: $input) { commit { oid } }
      }`,
      variables: {
        input: {
          branch: {repositoryNameWithOwner: repository, branchName: 'dev'},
          expectedHeadOid: sha,
          message: {headline: `chore(deps): set NytheraLib upper limit to <${upperLimit}`},
          fileChanges: {additions},
        },
      },
    });
    console.log(`${repository} dev uses NytheraLib <${upperLimit} at ${result.data.createCommitOnBranch.commit.oid}`);
  }
}

async function run() {
  const history = versionCheckpoint(process.argv[2]);
  const [owner, repo] = process.env.GITHUB_REPOSITORY.split('/');
  const github = await GitHub.create({owner, repo, token: process.env.GH_TOKEN, defaultBranch: 'dev'});
  console.log(`Release Please is using VERSION checkpoint ${history.checkpoint} on dev`);
  await openVersionPullRequest(github, history);

  if (process.env.GITHUB_REPOSITORY.toLowerCase() === libRepository.toLowerCase()) {
    const version = await pendingLibVersion(github);
    if (!version) return;

    const token = process.env.NYTHERA_RELEASE_TOKEN;
    if (!token) throw new Error('Set NYTHERA_RELEASE_TOKEN to update consumer dependency bounds');
    updateConsumerBounds(version, (endpoint, body) => {
      const args = ['api', endpoint];
      if (body) args.push('--input', '-');
      return JSON.parse(childProcess.execFileSync('gh', args, {
        encoding: 'utf8',
        env: {...process.env, GH_TOKEN: token},
        input: body && JSON.stringify(body),
      }));
    });
  }
}

if (require.main === module) {
  run().catch(error => {
    console.error(error);
    process.exitCode = 1;
  });
}

module.exports = {versionCheckpoint, openVersionPullRequest, pendingLibVersion, libUpperLimit, updateConsumerBounds};
