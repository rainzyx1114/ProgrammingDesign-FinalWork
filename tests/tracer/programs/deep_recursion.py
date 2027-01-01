def dive(n):
    if n == 0:
        return 0
    return 1 + dive(n - 1)


depth = dive(300)
print("depth =", depth)