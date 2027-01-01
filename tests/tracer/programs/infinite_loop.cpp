int main()
{
    volatile int i = 0;
    while (true) {
        ++i;
    }
    return 0;
}