import http.client, statistics, subprocess, sys, time, json
def sql(text, **v):
    a = ["docker", "exec", "-i", "vo149-db", "psql", "-U", "postgres", "-d", "kvitter", "-qAt"]
    for k, x in v.items(): a += ["-v", f"{k}={x}"]
    r = subprocess.run(a, input=text, capture_output=True, text=True)
    if r.stderr: print(r.stderr[:500])
    return r.stdout
SHARED = {"/api/tags"}
for users, posts in ((20, 20), (200, 500), (2000, 5000), (20000, 50000)):
    sql(open("seed.sql").read(), users=users, posts=posts)
    c = http.client.HTTPConnection("127.0.0.1", int(sys.argv[1]))
    spent = {}
    def get(path, who):
        t = time.perf_counter()
        c.request("GET", path, headers={"Cookie": f"__Host-session=s{who}; session=s{who}"})
        r = c.getresponse(); b = r.read()
        ms = (time.perf_counter() - t) * 1000
        assert r.status in (200, 204, 404), (path, r.status, b[:200])
        return ms
    get("/api/me", 1)
    if len(sys.argv) > 2:  # the two builds suggest the same people
        def body(port, who):
            k = http.client.HTTPConnection("127.0.0.1", port); k.request("GET", "/api/me/suggestions", headers={"Cookie": f"session=s{who}"}); return k.getresponse().read()
        n = min(users, 200)
        print("same suggestions:", sum(body(18149, w) == body(18150, w) for w in range(1, n, 10)), "of", len(range(1, n, 10)))
    sql("select pg_stat_statements_reset()") 
    for i in range(300):
        who = 1 + i % min(users, 200)
        name = f"u{(i * 7) % users + 1:06d}"
        post = posts * 5 - i
        side = ["/api/tags", "/api/me/suggestions"]
        page = [["/api/me", "/api/question?language=en", "/api/timeline"], ["/api/me", "/api/question?language=en", "/api/posts"],
                ["/api/me", f"/api/users/{name}", f"/api/users/{name}/posts"], ["/api/me", f"/api/posts/{post}", f"/api/posts/{post}/ancestors", f"/api/posts/{post}/replies"],
                ["/api/me", "/api/notifications"]][i % 5]
        for p in page + side:
            key = p.replace(name, "NAME").replace(str(post), "ID").split("?")[0]
            spent.setdefault(key, []).append(get(p, who))
    total = sum(map(sum, spent.values()))
    print(f"== {users} users, {posts} posts a day: {total/300:.1f} ms a page")
    for k, v in sorted(spent.items(), key=lambda x: -sum(x[1])):
        print(f"  {k:32} {sum(v)/total*100:5.1f}%  median {statistics.median(v):7.2f} ms  n {len(v)}")
    print(sql("select round(total_exec_time::numeric,0) || ' ms ' || calls || ' ' || left(regexp_replace(query, '\\s+', ' ', 'g'), 70) from pg_stat_statements where query not like '%pg_stat%' order by total_exec_time desc limit 5"))
