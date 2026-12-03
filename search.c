#include <stdio.h>

extern long long g_cmp;
extern long long g_dup_cmp;

int cmp3(int key, int value);

static int expand_dup(const int *a, int n, int pos, int key, int *first)
{
    int left = pos, right = pos;
    long long before = g_cmp;

    while (left > 0 && cmp3(key, a[left - 1]) == 0) left--;
    while (right < n - 1 && cmp3(key, a[right + 1]) == 0) right++;

    g_dup_cmp += g_cmp - before;
    *first = left;
    return right - left + 1;
}

int binary_search(const int *a, int n, int key, int *first)
{
    int low = 0, high = n - 1;

    while (low <= high) {
        int mid = low + (high - low) / 2;
        int comparison = cmp3(key, a[mid]);

        if (comparison == 0)
            return expand_dup(a, n, mid, key, first);

        if (comparison < 0)
            high = mid - 1;
        else
            low = mid + 1;
    }

    *first = -1;
    return 0;
}

int interpolation_search(const int *a, int n, int key, int *first)
{
    int low = 0, high = n - 1;

    while (low <= high) {
        int comparison = cmp3(key, a[low]);

        if (comparison < 0) break;
        if (comparison == 0)
            return expand_dup(a, n, low, key, first);

        comparison = cmp3(key, a[high]);

        if (comparison > 0) break;
        if (comparison == 0)
            return expand_dup(a, n, high, key, first);

        if (high - low < 2) break;

        int pos = low + (int)(((long long)(key - a[low]) *
                               (high - low)) / (a[high] - a[low]));

        comparison = cmp3(key, a[pos]);

        if (comparison == 0)
            return expand_dup(a, n, pos, key, first);

        if (comparison < 0)
            high = pos - 1;
        else
            low = pos + 1;
    }

    *first = -1;
    return 0;
}
