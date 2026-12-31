# Contributing

Bug reports, ideas, skins, extensions and code are all welcome.

## Report a bug
[Open an issue](https://github.com/mohammedshuaau/vein/issues) and say what you did, what happened, and which system you use.

Found a security problem? Please use **Report a vulnerability** on the Security page of this repository instead of an open issue.

## Make a skin or an extension
No need to touch Vein's code: see [Making a skin](guides/skins.md) and [Making commands and extensions](guides/extensions.md).

## Change the code
1. Build Vein as the [README](README.md#get-it-running) describes
2. The code is in `src/`, one folder for each subject. What differs between Mac, Windows and Linux belongs in `src/platform/`
3. Add a test for what you change. Tests stand beside the code, in files that end in `_tests.blood`
4. Run the checks:
   - `python3 scripts/tests.py` runs all tests, away from your own settings and clipboard
   - `python3 scripts/standards.py` checks the style
   - `scripts/finish.sh` does both and more, on a Mac
5. Open a pull request, and say on which system you tried it

For something big, open an issue first, so that nobody works for nothing.

What you send in comes under the same [MIT licence](LICENSE).
