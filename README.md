# ☢ Trefoil

**Open it: https://mathew3000.github.io/trefoil/**

A single-page viewer for Geiger counters running [Rad Pro](https://github.com/Gissio/radpro):
live dose rate with its 95 % confidence interval, average and accumulated dose since connecting, a graph,
CSV logging, and the history from the counter's own data log with the dose it adds up to.
It runs entirely in the browser over Web Serial; no data is sent anywhere.

**Needs** Chrome or Edge on a desktop computer, served over HTTPS (GitHub Pages works) or from localhost.
The counter must be connected by USB and the serial driver installed (CH340 on the Bosean FS-5000).
Developed for the Bosean FS-5000; other Rad Pro devices are untested.

## Feature requests and bugs
Please use [GitHub issues](https://github.com/Mathew3000/trefoil/issues).

## Publish with GitHub Pages
Push `index.html` to a repository, then choose Settings > Pages > Deploy from a branch.
