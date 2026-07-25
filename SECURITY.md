# Security Policy

## Supported Version

Security fixes target the latest `1.x` release.

## Deployment Boundary

The HTTP service on port `8080` has no authentication, authorization, or TLS.
It is designed only for a trusted local network. Do not expose the port to the
Internet, configure public port forwarding, or place it on an untrusted Wi-Fi
network.

Recording downloads are restricted to recognized `manual-*.mkv` and
`alarm-*.mkv` names and use directory-relative no-follow file APIs. These
controls reduce path and symlink risks but do not replace network access
control.

## Reporting a Vulnerability

Use GitHub Security Advisories to report vulnerabilities privately. Include
the affected commit, deployment topology, reproduction steps, and expected
impact. Do not publish sensitive device addresses, recordings, or credentials
in a public issue.
