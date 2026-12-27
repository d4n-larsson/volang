def node(depth, id):
    if depth == 0:
        return id % 7
    return node(depth - 1, id * 2) + node(depth - 1, id * 2 + 1)


print(node(24, 1))
