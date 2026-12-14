class Request:
    def __init__(self, id, user, size, flags, path, retries):
        self.id, self.user, self.size, self.flags, self.path, self.retries = id, user, size, flags, path, retries


def cost(r):
    return r.size * 3 + r.user % 7 + r.flags


paths = ["/", "/users", "/items"]
check = 0
for i in range(7000000):
    r = Request(i, i % 1000, i % 4096, i % 3, paths[i % 3], 0)
    if r.size > 2048:
        r.retries = r.retries + 1
    check = (check + cost(r) + r.retries + r.id % 5 + len(r.path)) % 1000000007
print(check)
