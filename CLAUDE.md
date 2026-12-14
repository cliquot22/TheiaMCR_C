# CLAUDE.md

Instructions for Claude Code in this repository.

## Git workflow: never commit directly to `main`

- Never commit or push to `main`, and never force-push to it.
- For every change, however small:
  1. Create a branch from the latest `main` (`claude/<short-topic>`).
  2. Commit there and push the branch.
  3. Open a pull request into `main`.
  4. Wait for the required status checks (`unit-tests` and CodeQL, where configured for this repo) to pass. Do not skip, disable or edit tests or workflows to get a green result.
  5. Merge the pull request only after the checks pass, then delete the branch.
- If a check fails, fix it on the branch and push again; do not bypass it.
- Do not merge a pull request that has failing or pending required checks.
