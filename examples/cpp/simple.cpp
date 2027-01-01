int main() {
    int nums[5];
    nums[0] = 1;
    nums[1] = 4;
    nums[2] = 9;
    nums[3] = 16;
    nums[4] = 25;
    int total = 0;
    int i = 0;
    while (i < 5) {
        total = total + nums[i];
        i = i + 1;
    }
    return 0;
}