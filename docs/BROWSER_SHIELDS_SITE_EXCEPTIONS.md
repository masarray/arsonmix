# BrowserRuntime site compatibility exceptions

Windows CEF BrowserRuntime inherits the mixer's global anti-ad setting by default. In a matched mixer and BrowserRuntime build, open Shields on a loaded web page and choose **Kecualikan situs ini** (or **Hapus pengecualian**). The action saves a setting for the next ArSonMiX launch; it does not reload the page or stop playing audio and does not alter the global setting. An older broker will not show the action.

For manual troubleshooting, to leave a specific site's content unchanged while retaining the global setting everywhere else, a tester can add an exact top-level hostname to `shields-site-exceptions.txt` in the CEF profile directory (the same directory the mixer passes via `--armix-profile`). Close the mixer/runtime before editing, then restart. Do not put URLs, query strings, account information, wildcards, or passwords in this file.

Example, one hostname per line:

```text
# Keep filtering enabled everywhere else.
www.example.com
```

Up to 16 exact ASCII hostnames (IDNs must be ASCII/Punycode), case-insensitive, 4096 bytes total. Blank lines and full-line comments starting with `#` are allowed. An invalid or oversized file leaves the global preference in effect for all sites. A host does not include its subdomains, and a request endpoint or subframe cannot be used as a substitute for the actual top-level page. Remove a line and restart to restore the global preference for that site.

For subresources, the existing CEF network matcher is skipped when the top-level frame host has an exception. For document cosmetic CSS, the current main-frame URL must match the requesting document and not be excepted. The existing YouTube-ad-descriptor script applies only to top-level `https://www.youtube.com`; a `www.youtube.com` exception prevents its registration and diagnostics. Nothing here changes media requests, mixes/routes audio, collects browsing data, reloads pages by itself, or modifies Chromium protections. Old runtimes ignore this file; existing mixer/CEF mailbox layouts and global switch are unchanged. The current status display reflects the global filter engine and its cumulative network count; it is not an assertion that filtering happened on a site that was excepted.

This is a local compatibility setting, not a full Brave port or a live settings panel. It follows the distinction between global defaults and per-site settings described in [Brave’s official Shields guide](https://support.brave.app/hc/en-us/articles/360023646212-How-do-I-configure-global-and-site-specific-Shields-settings), using exact hosts rather than claiming parity with all Brave site semantics.

Standalone policy checks:

```sh
c++ -std=c++20 -Wall -Wextra -Werror -pedantic tests/browser_shields_site_exceptions_test.cpp -o /tmp/site-policy-test
/tmp/site-policy-test 
```

A Windows broker qualification should additionally run a local dual-host fixture: test the same matchable script/image requested on an excepted and a non-excepted top-level page, with a cross-host subframe; check cosmetic CSS/receipt handling and continuous PCM during navigation. This is separate from live YouTube or Brave-catalog qualification.
www.youtube.com\nExample.test\n'
# Wrong selection should return exit code 2.
/tmp/site-policy-test 
```

A Windows broker qualification should additionally run a local dual-host fixture: test the same matchable script/image requested on an excepted and a non-excepted top-level page, with a cross-host subframe; check cosmetic CSS/receipt handling and continuous PCM during navigation. This is separate from live YouTube or Brave-catalog qualification.
www.youtube.com\nother.test\n'
```

A Windows broker qualification should additionally run a local dual-host fixture: test the same matchable script/image requested on an excepted and a non-excepted top-level page, with a cross-host subframe; check cosmetic CSS/receipt handling and continuous PCM during navigation. This is separate from live YouTube or Brave-catalog qualification.
