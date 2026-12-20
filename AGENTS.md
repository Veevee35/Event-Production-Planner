# Event Production Planner

Keep the Windows development app, GitHub main, the user's GitHub Desktop checkout and the Windows release together when shipping an update. Check both working copies and the current remote head first. Preserve work from either copy and never force-push or stage a missing working tree as deletions.

Follow [the Windows release checklist](Docs/WindowsRelease.md). Test the development package and build Shipping from the same source. Preserve the installer upgrade family and the user's project data. Update the checkout by fast-forward and verify the resulting commit and files. Record anything that could not be synchronized.

Use a new version for changed app or installer bytes. Leave the new GitHub release as a draft for the owner to attach the verified MSI and SHA-256 file and publish, unless the owner explicitly requests a different handoff. Keep private venue models, generated Unreal outputs and local tool configuration out of source control.
