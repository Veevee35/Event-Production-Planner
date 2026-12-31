"""Check the standby HTTP response repeatedly on the disposable failover cluster."""
from collections import Counter
from http.client import HTTPException
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "ShowServer"))
from test_resilience import ClusterTests


def main():
    cluster = ClusterTests()
    observed = Counter()
    try:
        cluster.setUp()
        for _ in range(100):
            try:
                reply = cluster.api("login", host=cluster.hosts["b"], expect=503)
                if not reply.get("error"):
                    raise ValueError("Standby sent an empty refusal")
                observed["503"] += 1
            except (OSError, HTTPException) as e:
                observed[type(e).__name__] += 1
        print(dict(observed))
        if observed["503"] != 100:
            raise SystemExit("Missing standby responses. A reset is not a confirmed refusal.")
    finally:
        cluster.doCleanups()


if __name__ == "__main__":
    main()
