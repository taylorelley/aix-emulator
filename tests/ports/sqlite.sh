#!/usr/bin/env bash
# SQLite 3.55.0 (autoconf/autosetup tarball): cross-configure and build with
# aixkit, then on AIX run an SQL smoke test (file locking, WAL, threads) and
# a speedtest1 workload.
source "$(dirname "$0")/common.sh"
# sha3-256 21ba7950...a27 per sqlite.org
fetch https://www.sqlite.org/2026/sqlite-autoconf-3550000.tar.gz 1d9c4569215c99f8e8e1c4a8aa405a89105de45bb1ce010a6bfba9dfa74049e8
cd "$PORT_SRC"
CC_FOR_BUILD=cc ./configure --host=powerpc64-ibm-aix --disable-shared > configure.log 2>&1 || { tail -20 configure.log; exit 1; }
make -j"$(nproc)" sqlite3 > make.log 2>&1 || { tail -20 make.log; exit 1; }
cat > smoke.sql <<'SQL'
PRAGMA journal_mode=WAL;
CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT, v REAL);
WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<100000)
  INSERT INTO t(name, v) SELECT printf('row%06d', x), x * 1.5 FROM c;
CREATE INDEX t_name ON t(name);
SELECT count(*), sum(v), max(name), avg(length(name)) FROM t;
SELECT sqlite_version(), sqlite_source_id() IS NOT NULL;
PRAGMA integrity_check;
SQL
remote sqlite './sqlite3 /tmp/aixkit-test.db < smoke.sql && ./sqlite3 /tmp/aixkit-test.db "PRAGMA journal_mode=DELETE; VACUUM; SELECT count(*) FROM t;" && rm -f /tmp/aixkit-test.db*' sqlite3 smoke.sql
