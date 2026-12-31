# Windows release checklist

## Sync the source

Check both copies for unpublished changes and compare them with the latest GitHub main commit. Use Git LFS for Unreal assets. Keep the cutaway hall and calibrated room tests separate from customer shows. Never include personal projects, models, logs, installation keys or cached vendor installers.

When updating the fixture catalog, run `python Build/Pack-FixtureModels.py` after building Models.bin. Check in the catalog and Geometry blocks together. The launch and packaging scripts rebuild Models.bin from these blocks and check its SHA-256. Run `Build/Restore-FixtureModels.ps1` before opening an editor directly from a fresh checkout.

## Build a version

Run `python -B Build/Pack-Guide65.py` after editing tutorial lessons. Include the resulting `Build/ShowPlanner/guide65.js` in the same change. Build the illustrated site with `node Docs/Tutorial/build.mjs` and check downloads with `node Docs/Tutorial/test-downloads.mjs`. The Windows drawing picker uses the Windows 10 SDK UnionMetadata and .NET Framework 4.8 targeting pack. Verify a local PDF page and an image when changing the picker.

The development Production checks generate the demonstration shows under `Saved/GeneratedPractice`. The Shipping build takes its two examples from there. Saved projects and imported models stay outside the repository.

Set up the [release test dependencies](../Build/QA/README.md) first, including Chromium, the Android test libraries and a JDK. Keep the locked test dependencies separate from the shipped app. Reserve the workstation for load and failover measurements. Supply at least one previous MSI, newest first. The release script now stops on a missing, skipped, timed-out or failed required group. It stores JUnit XML, JSON and per-command logs under `Checks-<version>` in the output directory. Review any failures and keep the evidence from each attempt.

The build records the Git head, dirty state and input hashes in a private source manifest and writes `BuildIdentity.json` beside each Windows archive. The release checks compare both native executables with the build outputs, verify planner and server parity and reject source drift. After committing, use the following from the same build root to match the tested inputs to the release commit. Pass `--repository` when the release was assembled in a separate checkout.

```powershell
python -B Build/QA/provenance.py $manifest --dev $developmentArchive --shipping $shippingArchive --repository $checkout --commit $releaseCommit
```

Keep the private manifests outside the installer and Git. The comparison covers the listed source inputs. Verify the LFS assets, engine build and cooked content separately. Use [the disposable upgrade rehearsal](../Build/QA/README.md#windows-upgrade) and [field checks](../Build/QA/FieldTrials.md) for the remaining hands-on validation.

1. Increment the three-part version in `Build/Installer/version.txt` and `Config/DefaultGame.ini`. Never replace the bytes of a published version.
2. On Windows with Unreal Engine 5.9, matching C++ tools and 64-bit Python 3.10 and Node.js 22 or newer, run the following in PowerShell. Supply earlier MSIs to verify upgrade compatibility. The optional TSAV_VC_REDIST variable selects the Visual C++ x64 redistributable.

   ```powershell
   .\Build\New-TSAVRelease.ps1 -UnrealRoot D:\UE_5.9 -PreviousInstaller 'D:\Releases\previous.msi'
   ```
3. The script builds the development app, runs the packaged checks, generates the gallery, creates a separate Shipping build and verifies the MSI and its embedded cabinet. Output goes to `Saved/WindowsRelease/Release/<version>`. Use a new output directory for a retry. Never stage from a live user installation.

   The Windows companion build compiles PlannerMail.exe with the 64-bit .NET Framework compiler in the Windows directory. Check the final Shipping helper with `python -B Build/ShowMail/test_mail.py <path-to-PlannerMail.exe>`. The test uses an isolated SMTP receiver on loopback. Use synthetic data on a disposable SMB share for a separate two-PC check. Confirm separate edits merge and a same-field conflict preserves a working copy. Verify printed equipment and cable labels on a phone before a warehouse rollout.
4. Check the launcher, the upgrade screen, Start menu and optional desktop shortcut. On a disposable Windows account, install the previous version, save a test project, run the upgrade, reopen the project and check that only one installed version remains. Verify repair and uninstall separately. Database checks alone cannot certify an in-place upgrade.
5. Preserve the per-user installation directory and UpgradeCode. Each version must have a new ProductCode. Keep earlier versions downloadable. Add the notes and checksum to Releases, then review the source changes, push main and verify its exact commit.
6. Run `Sync-GitHubCheckout.cmd -ExpectedCommit <commit>` from the development folder for the Documents checkout. It restores a completely empty, intact working tree and stops on uncommitted edits or divergence. Verify both copies against GitHub.
7. Save a GitHub release draft targeting that commit, named v followed by the version. Keep the MSI and its .sha256 file out of the Git tree. The owner attaches both files and publishes the draft. Confirm the public release tag, asset sizes and checksum after publication.
