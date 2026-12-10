# email-cleaner

A C++ command-line tool that scans several Outlook mailboxes, designates one as the
master account, and moves duplicate emails (across accounts or within one account)
and old verification-code emails into a `Duplicates` folder for later review and
deletion. Nothing is ever deleted by the tool itself.

Status: design in progress.
