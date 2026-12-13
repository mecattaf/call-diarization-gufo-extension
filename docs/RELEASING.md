# Releasing

A release is proposed only after the exact source revision, built and
installed the way users install it, has been served on the GPU and scored
against the evidence in [QUALITY.md](QUALITY.md). Every number in README,
QUALITY, the release notes and the registry pull request traces to a file
under [artifacts/](artifacts/).

GitHub writes for this repository use the authenticated `gh` CLI as
`mecattaf`. Before every write, run `gh api user --jq .login` and require that
exact login; verify the resulting author after writing. A connected app or
another account is not a fallback.

## Checklist

1. **Evidence.** Write `docs/QUALITY.md` and the JSON artifacts from the
   retained runs only. Update README "Results", the "Known to build" row
   (Gufo, commit, API, date) and `grep -c 'TODO(release)' README.md` is 0.
   Scrub host paths, host names and personal names from the artifacts. No
   audio, transcript or weight file is committed; artifacts carry scores,
   receipts and SHA-256 values.
2. **Source checks.** Gufo's `tools/models/lock.py --check` on the
   repository; `extension.json` is valid JSON with `api_version` equal to the
   floor in README "Gufo compatibility"; every included Gufo header is public
   or listed there; every linked library is declared or listed in README
   "Build requirements"; `patches/nvidia_sdk_details.patch` still applies to
   the pinned NeMo-Speech.cpp commit. No weights, compiled artifacts,
   credentials or unrelated files in the tree. Runtime inference makes no
   network calls and starts no processes.
3. **Build and qualify the release tree.** On the qualification machine, in
   fresh directories:
   - build the Gufo host the README names (`nix build <gufo>#sdk`) and the
     SDK (`nix build .#nemo-speech-cpp`);
   - `CMAKE_PREFIX_PATH=<SDK> gufo extension install <tree> --yes`, also with
     the network unshared and with an SDK built by README's non-Nix commands;
     `gufo diagnose --section extensions --json` lists `nemotron-transcribe`
     as available;
   - build and run the CPU test (README "Tests");
   - serve the installed module from that host on a private loopback port
     and send the overlap crop and the whole ES2004a fixture with the
     post-call client's default prompt; score them as in QUALITY.md and
     compare the responses with the production check. Record
     `docs/artifacts/release-gpu-check.json`.
4. **Commit and push `main`.** Install by Git URL at that exact commit with
   `gufo extension install <repository>@<commit>`, then offline from a fresh
   clone, in fresh directories; record
   `docs/artifacts/install-verification-<version>.json` (commit tested, module
   SHA-256, Gufo commit and API, date). That adds a commit, so repeat the
   install on the final commit and record the result in the release notes
   rather than in the tree. Compute the tree digest from a clean clone with
   the registry's `tools/registry.py digest`.
5. **Tag and release.** `git tag -a vX.Y.Z -m "call_diarization X.Y.Z"`,
   `git push origin vX.Y.Z`,
   `gh release create vX.Y.Z --title "call_diarization X.Y.Z" --notes-file <notes>`.
   The notes say what it is, the tested Gufo, the model revision, the hard
   numbers, limits, and the install command with the full commit hash. Mark
   a release that needs an unreleased Gufo as a pre-release. Verify the tag
   and release author.
6. **Registry entry.** In the fork of `gufo-org/gufo-extension`, on a branch
   synced with upstream `main`, write `extensions/call_diarization.json`:
   name `call_diarization`, the public repository URL, license expression
   `MIT AND Apache-2.0`, maintainer `@mecattaf`, version equal to
   `extension.json`, the full commit hash, the exact tree digest, the API
   floor, platform `linux` only, and concise notes grounded in the retained
   evidence. Run `tools/registry.py index`, `check` and
   `verify call_diarization`; all three must pass.
7. **Self-review, one pass**, against the registry's `REVIEW.md` and its
   review skill, with file and line evidence for each item. A finding that
   needs a source change means a new patch version (new commit, new tag, new
   digest), never a moved tag.
8. **Pull request.** Rebase on upstream `main`, regenerate `index.json`, push
   to the fork and open one pull request touching exactly
   `extensions/call_diarization.json` and `index.json`. While the floor names
   an unmerged Gufo change, open it as a draft that says so in its first line.
   Verify the author. A registry pull request is a submission, not a listing.

Never edit a merged release in place. A fix gets a new source commit, a new
version and a new reviewed release. Recompute the digest after the final
source change; local untracked files alter the tree digest too.

## 0.1.0 and gufo-org/gufo#1869

0.1.0 was built, installed and CPU-tested on Gufo built from
gufo-org/gufo#1869 at `3758017e71d39a50ad4482646326c917f72013b9` (extension
API 0.3.83). Its GPU check ran on the pull request's earlier head,
`6362adcd758635978afb0c5e600fdab2ec37064e`, which differs only in Gufo's
`CMakeLists.txt` (QUALITY.md section 2). **GPU re-qualification on the
merged Gufo release has not been run yet.** Before the registry pull request
leaves draft:

1. wait for #1869 to merge and for a Gufo release that carries it; note its
   extension API revision (the count of change records can move it from
   0.3.83);
2. set `api_version` to that revision, re-pin `flake.nix` to the merged
   gufo-org/gufo revision, and update README "Status", "Install" and "Gufo
   compatibility". This is a source change even when the number stays
   0.3.83, so it is a patch release (0.1.1), not an edit of 0.1.0;
3. repeat steps 3 to 7 above for 0.1.1 against that Gufo release,
   including the GPU re-qualification in step 3 (serve, score and compare
   with the production check), point the draft registry entry at 0.1.1, and
   only then mark the pull request ready.

### 0.1.1 so far

gufo-org/gufo#1869 was rebased on gufo-org/gufo main and answered its review
at `a7e85e603667b155819ff6c391d9f351961111e3` (extension API 0.3.96 there).
The review added `AsrRunner::DefaultNewTokens()` and
`TranscriptionResult::report_raw_model_text`, and the host now numbers
segments. 0.1.1 overrides the first (21,624 tokens), sets the second, raises
the floor to `>= 0.3.96` and pins that head in `flake.nix`. Steps 1 to 3
above still apply once the pull request merges: the floor and the pin move
to the merged revision, and 0.1.1 is tagged only then.
