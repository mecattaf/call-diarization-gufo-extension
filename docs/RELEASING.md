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
   retained runs only. Update README "Results" and the "Known to build" row
   (version, Gufo commit, API, date).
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
     with the production options, and send the overlap crop, the whole ES2004a
     fixture and the IS1009a holdout in that order (the production check's)
     with the post-call client's default prompt, then the whole recording as a
     new server's first request; score them as in QUALITY.md and compare the
     responses with the production check. Accept only complete results with
     verified GPU execution of encoder and decoder, DER within 0.2 points and
     cpWER within 0.5 points;
   - run the [call response checks](CALLS.md#reproduce-the-response-checks)
     on a short voiced clip. Reject a reserved token in the prompt and
     language separately. Confirm the next request still succeeds on the
     same process. For the long replay report text, attribution and timing
     differences separately, even if the aggregate scores match.
   - on the same build, check a request without `max_tokens`, the `json`,
     `text` and `verbose_json` formats, `stream=true`, and `gufo transcribe`
     with its default options. Record `docs/artifacts/release-gpu-check.json`.
     The file of the release before keeps its version in its name.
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
   numbers, limits, and the install command with the full commit hash. Say so
   when the release needs a Gufo built from `main`. Verify the tag and release
   author.
6. **Registry entry.** In the fork of `gufo-org/gufo-extension`, on a branch
   synced with upstream `main`, write `extensions/call_diarization.json`:
   name `call_diarization`, the public repository URL, license expression
   `MIT AND Apache-2.0`, maintainer `@mecattaf`, the catalogue fields
   (`base_model`, `quantization`, `drafting`, `image_input`), version equal to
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
   `extensions/call_diarization.json` and `index.json`. Verify the author. A
   registry pull request is a submission, not a listing.

Never edit a merged release in place. A fix gets a new source commit, a new
version and a new reviewed release. Recompute the digest after the final
source change; local untracked files alter the tree digest too.

## Gufo revision

Keep `api_version` at the minimum required extension API. Record the
pinned build revision and any additional builds on current Gufo in the
README under “Gufo compatibility”. The 0.1.5 candidate pins Gufo v0.45.0
`3b440f24` (API 0.3.138), was also built on `main` at `80fa31892f3c`
(API 0.3.147), and keeps the 0.3.110 floor tested on `e7b6c36e`.
The SDK uses only supported extension headers. A new API revision alone
does not require a new release.
