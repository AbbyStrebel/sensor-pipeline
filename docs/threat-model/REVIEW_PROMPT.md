# Prompt for a second reviewer

Use a different model from the one that wrote the model, so the two do not share blind spots. Give it these files as context: `THREAT_MODEL.md`, `.github/workflows/ci.yml`, `docs/self-hosted-runner.md`, `docs/phase-5-plan.md`, and `components/` source.

```
You are reviewing a threat model, not writing a new one. Read THREAT_MODEL.md.

1. List threats that are missing. Prefer ones tied to a specific line in ci.yml or the source. For each, name the file and the STRIDE category.
2. List threats in the model that are wrong, unrealistic for this architecture, or overrated. Explain why.
3. Check each claim tagged [verified] against the file it cites. Report any that the file does not support.
4. Check each [assumption] against official GitHub or ESP-IDF documentation. Cite the page.
5. Say where you are unsure. Do not guess about ESP32 eFuse or ROM behavior; say "not grounded" instead.

Return only findings. Do not rewrite the document.
```
