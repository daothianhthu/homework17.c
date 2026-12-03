#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define NUM_SUCCESS_KEYS 50
#define NUM_FAIL_KEYS 50
#define BUILD_REPEAT 2000

typedef struct {
    double cmp, idx_cmp, dup_cmp, ns;
} Result;

typedef int (*SearchFn)(const int *, int, int, int *);

typedef struct {
    char label[64];
    int kor, eng, math, total;
    int order;
} Student;

Student *g_st = NULL;
int g_n = 0;
int *g_tot = NULL;
extern long long g_cmp, g_idx_cmp, g_dup_cmp;
extern volatile long long g_sink;
extern int g_verbose;

int read_csv(const char *path);
void sort_students(void);
void copy_totals(int *totals);
double now_ns(void);

int binary_search(const int *, int, int, int *);
int interpolation_search(const int *, int, int, int *);
int index_search(const int *, int, int, int *);
int index_scan_only(const int *, int, int, int *);
void allocate_index(int n);
void free_index(void);
void build_index(const int *, int, int);

void verify(SearchFn, const int *, int, const char *);
Result measure(SearchFn, const int *, int);
int make_success_keys(int *, int);
int make_fail_keys(int *, int);
void describe_data(void);

int main(int argc, char **argv)
{
    int *success, *fail, *all;
    int success_count, fail_count, key_count;
    int m_start = 5, m_step = 5, m_max;

    for (int i = 1; i < argc;) {
        if (strcmp(argv[i], "-v") == 0) {
            g_verbose = 1;
            for (int j = i; j < argc - 1; j++)
                argv[j] = argv[j + 1];
            argc--;
        } else {
            i++;
        }
    }

    const char *path = (argc > 1) ? argv[1] : "students.csv";

    if (!read_csv(path) || g_n < 2) {
        fprintf(stderr, "Not enough data.\n");
        return 1;
    }

    sort_students();

    g_tot = (int *)malloc(sizeof(int) * g_n);
    if (!g_tot) {
        fprintf(stderr, "Memory allocation failed.\n");
        free(g_st);
        return 1;
    }
    copy_totals(g_tot);

    m_max = (int)(2.2 * sqrt((double)g_n));
    if (m_max < 200) m_max = 200;
    if (m_max > g_n) m_max = g_n;
    if (m_max >= 300) {
        m_start = 10;
        m_step = 10;
    }

    if (argc > 2) m_start = atoi(argv[2]);
    if (argc > 3) m_step = atoi(argv[3]);
    if (argc > 4) m_max = atoi(argv[4]);

    if (m_start < 1) m_start = 1;
    if (m_step < 1) m_step = 1;
    if (m_max > g_n) m_max = g_n;

    if (g_verbose) describe_data();

    success = (int *)malloc(sizeof(int) * NUM_SUCCESS_KEYS);
    fail = (int *)malloc(sizeof(int) * (NUM_FAIL_KEYS + 2));
    all = (int *)malloc(sizeof(int) *
                        (NUM_SUCCESS_KEYS + NUM_FAIL_KEYS + 2));

    success_count = make_success_keys(success, NUM_SUCCESS_KEYS);
    fail_count = make_fail_keys(fail, NUM_FAIL_KEYS);

    memcpy(all, success, sizeof(int) * success_count);
    memcpy(all + success_count, fail, sizeof(int) * fail_count);
    key_count = success_count + fail_count;

    if (g_verbose) {
        printf("Setup: %d success keys + %d fail keys | "
               "100 repeats/key x 10 trials\n\n",
               success_count, fail_count);
    }

    /* Experiment 1 */
    verify(binary_search, all, key_count, "binary");
    verify(interpolation_search, all, key_count, "interpolation");

    measure(binary_search, all, key_count);
    measure(interpolation_search, all, key_count);

    {
        Result binary = measure(binary_search, all, key_count);
        Result interpolation = measure(interpolation_search, all, key_count);
        Result binary_success = measure(binary_search, success, success_count);
        Result interpolation_success =
            measure(interpolation_search, success, success_count);
        Result binary_fail = measure(binary_search, fail, fail_count);
        Result interpolation_fail =
            measure(interpolation_search, fail, fail_count);

        printf("[Experiment 1]\n");
        printf("%-22s %-16s %s\n",
               "Method", "Avg.Comparisons", "Avg.Time(ns)");
        printf("------------------------------------------------------\n");
        printf("%-22s %12.2f %14.1f\n",
               "Binary Search", binary.cmp, binary.ns);
        printf("%-22s %12.2f %14.1f\n",
               "Interpolation Search", interpolation.cmp, interpolation.ns);

        if (g_verbose) {
            printf("\n(Detail: Search = comparisons before duplicate scan; "
                   "Dup = extra duplicate comparisons)\n");
            printf("%-22s %-8s %-8s %-8s %-16s %s\n",
                   "Method", "Case", "Search", "Dup",
                   "Avg.Comparisons", "Avg.Time(ns)");
            printf("---------------------------------------------------------------------------\n");

#define PRINT_ROW(name, case_name, result) \
            printf("%-22s %-8s %-8.2f %-8.2f %-16.2f %.1f\n", \
                   name, case_name, (result).cmp - (result).dup_cmp, \
                   (result).dup_cmp, (result).cmp, (result).ns)

            PRINT_ROW("Binary Search", "success", binary_success);
            PRINT_ROW("Binary Search", "fail", binary_fail);
            PRINT_ROW("Interpolation Search", "success", interpolation_success);
            PRINT_ROW("Interpolation Search", "fail", interpolation_fail);

            printf("Interpolation / Binary ratio: comparisons %.2f, time %.2f\n",
                   interpolation.cmp / binary.cmp,
                   interpolation.ns / binary.ns);
        }
    }

    /* Experiment 2 */
    {
        int count = 0, best_comparison_m = -1, best_time_m = -1;
        double best_comparisons = 1e18;
        double best_comparison_time = 1e18;
        double best_time = 1e18;

        int *sizes = (int *)malloc(sizeof(int) * (m_max + 2));
        Result *results = (Result *)malloc(sizeof(Result) * (m_max + 2));
        double *build_times = (double *)malloc(sizeof(double) * (m_max + 2));
        double *index_times = (double *)malloc(sizeof(double) * (m_max + 2));

        allocate_index(g_n);

        for (int m = m_start; m <= m_max; m += m_step) {
            double start, end;

            start = now_ns();
            for (int repeat = 0; repeat < BUILD_REPEAT; repeat++) {
                build_index(g_tot, g_n, m);
                g_sink += g_tot[0];
            }
            end = now_ns();
            build_times[count] = (end - start) / BUILD_REPEAT;

            build_index(g_tot, g_n, m);
            verify(index_search, all, key_count, "index");
            measure(index_search, all, key_count);
            results[count] = measure(index_search, all, key_count);

            measure(index_scan_only, all, key_count);
            index_times[count] =
                measure(index_scan_only, all, key_count).ns;

            sizes[count] = m;

            if (results[count].cmp < best_comparisons - 1e-9 ||
                (fabs(results[count].cmp - best_comparisons) <= 1e-9 &&
                 results[count].ns < best_comparison_time)) {
                best_comparisons = results[count].cmp;
                best_comparison_time = results[count].ns;
                best_comparison_m = m;
            }

            if (results[count].ns < best_time) {
                best_time = results[count].ns;
                best_time_m = m;
            }

            count++;
        }

        printf("\n[Experiment 2]\n");
        printf("%-15s %-16s %s\n",
               "Index Size (m)", "Avg.Comparisons", "Avg.Time(ns)");
        printf("------------------------------------------------\n");

        for (int i = 0; i < count; i++) {
            printf("%-15d %12.2f %14.1f\n",
                   sizes[i], results[i].cmp, results[i].ns);
        }

        if (g_verbose) {
            printf("\n(Detail: index-table scan vs in-block scan; "
                   "index build cost separate)\n");
            printf("%-6s %-9s %-10s %-12s %-9s %-11s %-12s %-10s %s\n",
                   "m", "BlockSize", "IndexComp", "InBlockComp", "Total",
                   "IndexTime", "InBlockTime", "TotalTime", "Build(ns)");
            printf("------------------------------------------------------------------\n");

            for (int i = 0; i < count; i++) {
                int block_size = (g_n + sizes[i] - 1) / sizes[i];
                double in_block_time = results[i].ns - index_times[i];
                if (in_block_time < 0) in_block_time = 0;

                printf("%-6d %-9d %-10.2f %-12.2f %-9.2f "
                       "%-11.1f %-12.1f %-10.1f %.1f\n",
                       sizes[i], block_size, results[i].idx_cmp,
                       results[i].cmp - results[i].idx_cmp,
                       results[i].cmp, index_times[i], in_block_time,
                       results[i].ns, build_times[i]);
            }
        }

        printf("\nBest Index Size : %d\n", best_comparison_m);

        if (g_verbose) {
            printf("(lowest avg. comparisons = %.2f)\n", best_comparisons);
            printf("Best Index Size by time : %d (lowest avg. time = %.1f ns)\n",
                   best_time_m, best_time);
            printf("Reference: sqrt(n) = %.1f\n", sqrt((double)g_n));
        }

        free_index();
        free(sizes);
        free(results);
        free(build_times);
        free(index_times);
    }

    free(success);
    free(fail);
    free(all);
    free(g_tot);
    free(g_st);

    return 0;
}
