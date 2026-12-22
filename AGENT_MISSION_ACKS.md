# Temporary acknowledgement ledger

Append one entry per active agent session after it has fetched the latest `main` and read `AGENT_MISSION.md` in full. Do not include secrets.

Format:
- Session: <stable session label>
- Read commit: <full Git SHA>
- Acknowledged at (UTC): <ISO-8601 timestamp>
- Assigned role: <coordinator / workload / review / integration>

The coordinator must reconcile this ledger against the actual active-session list before deleting the temporary mission.
