#include <stdlib.h>
extern long long g_cmp;
extern long long g_idx_cmp;

int cmp3(int key, int value);

static int *g_imax = NULL;
static int *g_ipos = NULL;
static int g_m = 0;
static int g_bs = 0;

void allocate_index(int n)
{
    g_imax = (int *)malloc(sizeof(int) * n);
    g_ipos = (int *)malloc(sizeof(int) * n);
}

void free_index(void)
{
    free(g_imax);
    free(g_ipos);
    g_imax = NULL;
    g_ipos = NULL;
}

void build_index(const int *a, int n, int m)
{
    int block_size = (n + m - 1) / m;
    int entries = (n + block_size - 1) / block_size;

    for (int j = 0; j < entries; j++) {
        int start = j * block_size;
        int end = start + block_size;
        if (end > n) end = n;

        g_ipos[j] = start;
        g_imax[j] = a[end - 1];
    }

    g_bs = block_size;
    g_m = entries;
}

int index_search(const int *a, int n, int key, int *first)
{
    int j = 0;
    int count = 0;
    long long before = g_cmp;

    *first = -1;

    while (j < g_m && cmp3(key, g_imax[j]) > 0)
        j++;

    g_idx_cmp += g_cmp - before;

    if (j == g_m) return 0;

    while (j < g_m) {
        int start = g_ipos[j];
        int end = (j + 1 < g_m) ? g_ipos[j + 1] : n;
        int last_comparison = 0;

        for (int i = start; i < end; i++) {
            int comparison = cmp3(key, a[i]);
            last_comparison = comparison;

            if (comparison < 0)
                return count;

            if (comparison == 0) {
                if (count == 0) *first = i;
                count++;
            }
        }

        if (last_comparison != 0) break;
        j++;
    }

    return count;
}

int index_scan_only(const int *a, int n, int key, int *first)
{
    int j = 0;
    (void)a;
    (void)n;

    *first = -1;
    while (j < g_m && cmp3(key, g_imax[j]) > 0)
        j++;

    return j;
}
