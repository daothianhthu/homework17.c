#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define REPEAT_PER_KEY 100
#define NUM_TRIALS 10

extern int g_n;
extern int *g_tot;
extern long long g_cmp, g_idx_cmp, g_dup_cmp;
extern volatile long long g_sink;

double now_ns(void);

typedef int (*SearchFn)(const int *, int, int, int *);

typedef struct {
    double cmp, idx_cmp, dup_cmp, ns;
} Result;

static int brute_count(int key)
{
    int count = 0;
    for (int i = 0; i < g_n; i++)
        if (g_tot[i] == key) count++;
    return count;
}

void verify(SearchFn fn, const int *keys, int key_count, const char *name)
{
    for (int i = 0; i < key_count; i++) {
        int first;
        int count = fn(g_tot, g_n, keys[i], &first);
        int expected = brute_count(keys[i]);

        if (count != expected ||
            (expected > 0 &&
             (first < 0 || g_tot[first] != keys[i] ||
              (first > 0 && g_tot[first - 1] == keys[i])))) {
            fprintf(stderr,
                    "VERIFY FAILED: %s key=%d got=%d expected=%d\n",
                    name, keys[i], count, expected);
            exit(1);
        }
    }
}

Result measure(SearchFn fn, const int *keys, int key_count)
{
    Result result;
    double total_ns = 0;
    long long comparison_sum = 0, index_sum = 0, duplicate_sum = 0;
    long long searches = 0;
    long long sink = 0;
    int first;

    for (int trial = 0; trial < NUM_TRIALS; trial++) {
        g_cmp = 0;
        g_idx_cmp = 0;
        g_dup_cmp = 0;

        double start = now_ns();

        for (int repeat = 0; repeat < REPEAT_PER_KEY; repeat++)
            for (int k = 0; k < key_count; k++)
                sink += fn(g_tot, g_n, keys[k], &first);

        double end = now_ns();

        total_ns += end - start;
        comparison_sum += g_cmp;
        index_sum += g_idx_cmp;
        duplicate_sum += g_dup_cmp;
        searches += (long long)REPEAT_PER_KEY * key_count;
    }

    g_sink += sink;

    result.cmp = (double)comparison_sum / searches;
    result.idx_cmp = (double)index_sum / searches;
    result.dup_cmp = (double)duplicate_sum / searches;
    result.ns = total_ns / searches;

    return result;
}

int make_success_keys(int *keys, int wanted)
{
    if (wanted > g_n) wanted = g_n;

    for (int i = 0; i < wanted; i++) {
        int position = (wanted == 1) ? 0 :
            (int)((long long)i * (g_n - 1) / (wanted - 1));
        keys[i] = g_tot[position];
    }

    return wanted;
}

int make_fail_keys(int *keys, int wanted)
{
    int minimum = g_tot[0];
    int maximum = g_tot[g_n - 1];
    int range = maximum - minimum + 1;
    int count = 0, missing_count = 0;

    char *present = (char *)calloc((size_t)range, 1);
    int *missing = (int *)malloc(sizeof(int) * (range + 1));

    for (int i = 0; i < g_n; i++)
        present[g_tot[i] - minimum] = 1;

    for (int value = 0; value < range; value++)
        if (!present[value]) missing[missing_count++] = minimum + value;

    int inside = wanted - 2;
    if (inside > missing_count) inside = missing_count;

    for (int i = 0; i < inside; i++) {
        int position = (inside == 1) ? 0 :
            (int)((long long)i * (missing_count - 1) / (inside - 1));
        keys[count++] = missing[position];
    }

    keys[count++] = minimum - 1;
    keys[count++] = maximum + 1;

    free(present);
    free(missing);
    return count;
}

void describe_data(void)
{
    int n = g_n, minimum = g_tot[0], maximum = g_tot[n - 1];
    double mean = 0, variance = 0, deviation = 0;
    int distinct = 1, run = 1, max_duplicate = 1;

    for (int i = 0; i < n; i++) mean += g_tot[i];
    mean /= n;

    for (int i = 0; i < n; i++)
        variance += (g_tot[i] - mean) * (g_tot[i] - mean);
    variance /= n;

    for (int i = 1; i < n; i++) {
        if (g_tot[i] != g_tot[i - 1]) {
            distinct++;
            run = 1;
        } else {
            run++;
            if (run > max_duplicate) max_duplicate = run;
        }
    }

    if (maximum > minimum) {
        for (int i = 0; i < n; i++) {
            double d = fabs((double)(g_tot[i] - minimum) /
                            (maximum - minimum) -
                            (n > 1 ? (double)i / (n - 1) : 0));
            if (d > deviation) deviation = d;
        }
    }

    printf("[Data]\n");
    printf("Students: %d | Total score: min=%d max=%d mean=%.2f median=%d stddev=%.2f\n",
           n, minimum, maximum, mean, g_tot[n / 2], sqrt(variance));
    printf("Distinct totals: %d | Max duplicates for one total: %d\n",
           distinct, max_duplicate);
    printf("Max deviation from a uniform (linear) distribution: %.3f\n",
           deviation);

    {
        int bins = 10, histogram[10] = {0}, max_bin = 1;

        for (int i = 0; i < n; i++) {
            int bin = (maximum == minimum) ? 0 :
                (int)((long long)(g_tot[i] - minimum) * bins /
                      (maximum - minimum + 1));
            histogram[bin]++;
        }

        for (int bin = 0; bin < bins; bin++)
            if (histogram[bin] > max_bin) max_bin = histogram[bin];

        printf("Histogram of total score (10 equal-width bins):\n");
        for (int bin = 0; bin < bins; bin++) {
            int low = minimum +
                (int)((long long)bin * (maximum - minimum + 1) / bins);
            int high = minimum +
                (int)((long long)(bin + 1) * (maximum - minimum + 1) / bins) - 1;

            printf("  %4d-%4d | %5d ", low, high, histogram[bin]);
            for (int s = 0; s < histogram[bin] * 40 / max_bin; s++)
                putchar('#');
            putchar('\n');
        }
    }

    printf("\n");
}
