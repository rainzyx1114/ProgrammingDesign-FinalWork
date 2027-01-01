import heapq

# heapq 没有独立类型：跟踪器看到 heappush/heappop 作用在这个列表上，
# 就把它标成堆，「数据结构」面板按 2i+1 / 2i+2 的树形来画。
heap = []
for v in [5, 3, 8, 1, 4, 7, 9]:
    heapq.heappush(heap, v)

sorted_nums = []
while heap:
    sorted_nums.append(heapq.heappop(heap))

print("sorted =", sorted_nums)