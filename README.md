# 🍕 [Group 1] — ME218a Pizza Arcade Game

**Team:** [Bryan Park] · [Run Shi] · [Caleb Liow]

---

## Git workflow

- **Never push directly to `main`.** `main` should always build and run the game.
- One branch per feature: `git checkout -b display-service`
- `git pull` on `main` before starting, and merge `main` into your branch often.
- Merge through a pull request after a teammate takes a quick look.
- Clear commit messages: "Add inactivity timeout to GameSM", not "stuff".
- Before each checkoff: `git tag checkoff-1` then `git push --tags`

### Start a new feature
Always pull the latest `main` first, then make a branch for your work:

```bash
git checkout main
git pull
git checkout -b display-service
```

### Save and upload your work
Commit small, working changes with clear messages:

```bash
git add src/DisplayService.c src/DisplayService.h
git commit -m "Show current order on display"
git push -u origin display-service
```

Then open a pull request on GitHub to merge into `main`.

### Stay in sync with `main`
Merge `main` into your branch often so you don't drift apart:

```bash
git checkout main
git pull
git checkout display-service
git merge main
```

### Tag working versions
Tag the commit whenever the game works on hardware, especially before a checkoff.
A tag is a permanent bookmark, so you can always get back to that exact version.

```bash
git tag -a checkoff-1 -m "Order display and scoring working"  # tag current commit
git push --tags                                               # tags don't upload with a normal push
```

Other useful tag commands:

```bash
git tag                       # list all tags
git checkout checkoff-1       # go back to a tagged version (return with: git checkout main)
git diff checkoff-1 main      # see everything that changed since the checkoff
```

> **Note:** Checking out a tag puts you in "detached HEAD" mode. That's fine for
> building and testing, but don't commit there. To fix something from that version,
> branch off it first: `git checkout -b hotfix checkoff-1`



## Checkoff log
| Checkoff | Date | Tag | Notes |
|----------|------|-----|-------|
| [Design review] | [MM/DD] | — | |
| [Checkoff 1] | [MM/DD] | `checkoff-1` | |
| [Final demo] | [MM/DD] | `final` | |

## Known issues / TODO
- [ ] [Item]
