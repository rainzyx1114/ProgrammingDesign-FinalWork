def factorial(n):
    if n <= 1:
        return 1
    return n * factorial(n - 1)


n = 6
result = factorial(n)
print("factorial(%d) = %d" % (n, result))