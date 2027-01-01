#include <iostream>

int factorial(int n)
{
    if (n <= 1) return 1;
    return n * factorial(n - 1);
}

int main()
{
    int n = 6;
    int result = factorial(n);
    std::cout << "factorial(" << n << ") = " << result << std::endl;
    return 0;
}