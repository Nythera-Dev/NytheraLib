const childProcess = require('node:child_process');
const {readFileSync} = require('node:fs');
const {resolve} = require('node:path');
const {GitHub, Manifest} = require('release-please');

const pending = 'autorelease: pending';
const versionBranch = /^release-please--branches--dev(?:--components--.+)?$/;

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

async function run() {
  const history = versionCheckpoint(process.argv[2]);
  const [owner, repo] = process.env.GITHUB_REPOSITORY.split('/');
  const github = await GitHub.create({owner, repo, token: process.env.GH_TOKEN, defaultBranch: 'dev'});
  console.log(`Release Please is using VERSION checkpoint ${history.checkpoint} on dev`);
  await openVersionPullRequest(github, history);
}

if (require.main === module) {
  run().catch(error => {
    console.error(error);
    process.exitCode = 1;
  });
}

module.exports = {versionCheckpoint, openVersionPullRequest};
