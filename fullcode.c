/*
 * Assignment 17 : Performance analysis of Interpolation Search and Indexed Search
 *
 * Build : gcc -O2 -std=c99 -o fullcode fullcode.c -lm
 * Usage : ./fullcode students.csv [m_start m_step m_max] [-v]
 *         (-v : also print data statistics, success/fail detail, index cost split)
 *         (default sweep: step 5 up to max(200, 2.2*sqrt(n)); step 10 when that max >= 300)
 *
 * Search key = total score (Korean + English + Math).
 * Comparison-count rule (identical for ALL algorithms):
 *   every comparison between the search key and a data value
 *   (an element total or an index-table maximum) counts as ONE comparison.
 *   Loop-bound / array-index checks (i < n, lo <= hi ...) are NOT counted.
 */
#define _CRT_SECURE_NO_WARNINGS
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

/* ---------------- experiment parameters ---------------- */
#define NUM_SUCCESS_KEYS 50   /* keys that exist in the data              */
#define NUM_FAIL_KEYS    50   /* keys that do not exist in the data       */
#define REPEAT_PER_KEY   100  /* repeat each key this many times / trial  */
#define NUM_TRIALS       10   /* number of whole-experiment repetitions   */
#define BUILD_REPEAT     2000 /* repetitions when timing index building   */

/* ---------------- data ---------------- */
typedef struct {
    char label[64];
    int kor, eng, math, total;
    int order;                 /* original line order (stable sort)       */
} Student;

static Student *g_st = NULL;
static int g_n = 0;
static int *g_tot = NULL;      /* sorted totals (search array)            */

/* ---------------- counters ---------------- */
static long long g_cmp = 0;        /* all key-vs-data comparisons          */
static long long g_idx_cmp = 0;    /* comparisons made on the index table  */
static long long g_dup_cmp = 0;    /* comparisons spent collecting duplicates */
static volatile long long g_sink = 0;
static int g_verbose = 0;          /* -v : print extra analysis output */

static inline int cmp3(int key, int v) { g_cmp++; return (key > v) - (key < v); }

/* ---------------- timer ---------------- */
static double now_ns(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1e9 / (double)f.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
#endif
}

/* ---------------- CSV reading ---------------- */
static int qsort_cmp(const void *x, const void *y)
{
    const Student *a = x, *b = y;
    if (a->total != b->total) return (a->total > b->total) - (a->total < b->total);
    return (a->order > b->order) - (a->order < b->order);
}

static int parse_int(const char *s, int *out)
{
    char *end; long v;
    while (*s == ' ' || *s == '\t' || *s == '"') s++;
    if (!*s) return 0;
    v = strtol(s, &end, 10);
    if (end == s) return 0;
    while (*end == ' ' || *end == '\t' || *end == '"') end++;
    if (*end) return 0;
    *out = (int)v;
    return 1;
}

static int split(char *line, char **f, int maxf)
{
    int n = 0;
    f[n++] = line;
    for (char *p = line; *p && n < maxf; p++)
        if (*p == ',') { *p = '\0'; f[n++] = p + 1; }
    return n;
}

static void to_lower(char *dst, const char *src, size_t cap)
{
    size_t i = 0;
    for (; src[i] && i + 1 < cap; i++) dst[i] = (char)tolower((unsigned char)src[i]);
    dst[i] = '\0';
}

static int has_any(const char *s, const char *a, const char *b)
{
    char low[256]; to_lower(low, s, sizeof low);
    return strstr(s, a) || strstr(low, b);
}

static int read_csv(const char *path)
{
    FILE *fp = fopen(path, "r");
    char line[2048], *f[64];
    int ck = -1, ce = -1, cm = -1;   /* column indices from header (if any) */
    int cap = 256, lineno = 0, skipped = 0;
    if (!fp) { fprintf(stderr, "Cannot open %s\n", path); return 0; }
    g_st = malloc(sizeof(Student) * cap);

    while (fgets(line, sizeof line, fp)) {
        int nf, k, e, m, tk, te, tm;
        char *p = line;
        size_t L;
        lineno++;
        if (lineno == 1 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
            p += 3;                                   /* skip UTF-8 BOM */
        L = strlen(p);
        while (L && (p[L-1] == '\n' || p[L-1] == '\r')) p[--L] = '\0';
        if (!L) continue;
        nf = split(p, f, 64);

        /* decide the score columns */
        tk = (ck >= 0) ? ck : nf - 3;
        te = (ce >= 0) ? ce : nf - 2;
        tm = (cm >= 0) ? cm : nf - 1;
        if (tk < 0 || tk >= nf || te >= nf || tm >= nf || te < 0 || tm < 0 ||
            !parse_int(f[tk], &k) || !parse_int(f[te], &e) || !parse_int(f[tm], &m)) {
            /* header (or bad line): try to detect the score columns by name */
            if (g_n == 0 && ck < 0) {
                for (int i = 0; i < nf; i++) {
                    if (has_any(f[i], "국어", "korean") || has_any(f[i], "국어", "kor")) ck = i;
                    else if (has_any(f[i], "영어", "english") || has_any(f[i], "영어", "eng")) ce = i;
                    else if (has_any(f[i], "수학", "math")) cm = i;
                }
                if (!(ck >= 0 && ce >= 0 && cm >= 0)) ck = ce = cm = -1;
            }
            skipped++;
            continue;
        }
        if (g_n == cap) { cap *= 2; g_st = realloc(g_st, sizeof(Student) * cap); }
        Student *s = &g_st[g_n];
        s->label[0] = '\0';
        for (int i = 0; i < nf; i++) {          /* label = non-score columns */
            if (i == tk || i == te || i == tm) continue;
            if (strlen(s->label) + strlen(f[i]) + 2 < sizeof s->label) {
                if (s->label[0]) strcat(s->label, " ");
                strcat(s->label, f[i]);
            }
        }
        s->kor = k; s->eng = e; s->math = m;
        s->total = k + e + m;
        s->order = g_n++;
    }
    fclose(fp);
    if (skipped && g_verbose) printf("(skipped %d non-data line(s), e.g. header)\n", skipped);
    return g_n;
}

/* ---------------- search algorithms ---------------- */
/* All return the number of students whose total == key and set *first. */

static int expand_dup(const int *a, int n, int pos, int key, int *first)
{
    int l = pos, r = pos;
    long long c0 = g_cmp;
    while (l > 0     && cmp3(key, a[l-1]) == 0) l--;
    while (r < n - 1 && cmp3(key, a[r+1]) == 0) r++;
    g_dup_cmp += g_cmp - c0;
    *first = l;
    return r - l + 1;
}

static int binary_search(const int *a, int n, int key, int *first)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int c = cmp3(key, a[mid]);
        if (c == 0) return expand_dup(a, n, mid, key, first);
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    *first = -1;
    return 0;
}

static int interpolation_search(const int *a, int n, int key, int *first)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int c = cmp3(key, a[lo]);
        if (c < 0) break;
        if (c == 0) return expand_dup(a, n, lo, key, first);
        c = cmp3(key, a[hi]);
        if (c > 0) break;
        if (c == 0) return expand_dup(a, n, hi, key, first);
        /* here a[lo] < key < a[hi]  ->  a[lo] < a[hi] */
        if (hi - lo < 2) break;
        int pos = lo + (int)(((long long)(key - a[lo]) * (hi - lo)) / (a[hi] - a[lo]));
        c = cmp3(key, a[pos]);
        if (c == 0) return expand_dup(a, n, pos, key, first);
        if (c < 0) hi = pos - 1; else lo = pos + 1;
    }
    *first = -1;
    return 0;
}

/* ---------------- index table ---------------- */
static int *g_imax = NULL, *g_ipos = NULL;   /* index table arrays   */
static int  g_m = 0, g_bs = 0;                /* effective entries, block size */

static void build_index(const int *a, int n, int m)
{
    int bs = (n + m - 1) / m;
    int me = (n + bs - 1) / bs;
    for (int j = 0; j < me; j++) {
        int start = j * bs;
        int end = start + bs; if (end > n) end = n;
        g_ipos[j] = start;
        g_imax[j] = a[end - 1];         /* maximum total of the block */
    }
    g_bs = bs; g_m = me;
}

static int index_search(const int *a, int n, int key, int *first)
{
    int j = 0;
    int cnt = 0;

    long long c0 = g_cmp;
    *first = -1;

    /* Step 1: Find the correct block using index table */
    while (j < g_m && cmp3(key, g_imax[j]) > 0) {
        j++;
    }

    g_idx_cmp += g_cmp - c0;

    /* Key is greater than every block maximum */
    if (j == g_m) {
        return 0;
    }

    /* Step 2: Sequential search inside the selected block */
    while (j < g_m) {

        int start = g_ipos[j];
        int end = (j + 1 < g_m) ? g_ipos[j + 1] : n;
        int last_cmp = 0;

        for (int i = start; i < end; i++) {

            int c = cmp3(key, a[i]);
            last_cmp = c;

            if (c < 0) {
                return cnt;
            }

            if (c == 0) {
                if (cnt == 0) {
                    *first = i;
                }

                cnt++;
            }
        }

        /*
         * If the last element equals the key,
         * duplicates may continue into the next block.
         */
        if (last_cmp != 0) {
            break;
        }

        j++;
    }

    return cnt;
}



/* Index-table scan only (no in-block scan): used to time the index phase separately. */
static int index_scan_only(const int *a, int n, int key, int *first)
{
    int j = 0;
    (void)a; (void)n;
    *first = -1;
    while (j < g_m && cmp3(key, g_imax[j]) > 0) j++;
    return j;
}

/* ---------------- measurement ---------------- */
typedef int (*SearchFn)(const int *, int, int, int *);
typedef struct { double cmp, idx_cmp, dup_cmp, ns; } Result;

static int brute_count(int key)
{
    int c = 0;
    for (int i = 0; i < g_n; i++) if (g_tot[i] == key) c++;
    return c;
}

static void verify(SearchFn fn, const int *keys, int nk, const char *name)
{
    for (int i = 0; i < nk; i++) {
        int first, c = fn(g_tot, g_n, keys[i], &first);
        int b = brute_count(keys[i]);
        if (c != b || (b > 0 && (first < 0 || g_tot[first] != keys[i] || (first > 0 && g_tot[first-1] == keys[i])))) {
            fprintf(stderr, "VERIFY FAILED: %s key=%d got=%d expected=%d\n", name, keys[i], c, b);
            exit(1);
        }
    }
}

static Result measure(SearchFn fn, const int *keys, int nk)
{
    Result r; double total_ns = 0; long long cmp_sum = 0, idx_sum = 0, dup_sum = 0, searches = 0;
    int first;
    long long sink = 0;
    for (int t = 0; t < NUM_TRIALS; t++) {
        g_cmp = 0; g_idx_cmp = 0; g_dup_cmp = 0;
        double t0 = now_ns();
        for (int rep = 0; rep < REPEAT_PER_KEY; rep++)
            for (int k = 0; k < nk; k++)
                sink += fn(g_tot, g_n, keys[k], &first);
        double t1 = now_ns();
        total_ns += t1 - t0;
        cmp_sum += g_cmp; idx_sum += g_idx_cmp; dup_sum += g_dup_cmp;
        searches += (long long)REPEAT_PER_KEY * nk;
    }
    g_sink += sink;
    r.cmp = (double)cmp_sum / searches;
    r.idx_cmp = (double)idx_sum / searches;
    r.dup_cmp = (double)dup_sum / searches;
    r.ns = total_ns / searches;
    return r;
}

/* ---------------- key selection ---------------- */
static int make_success_keys(int *keys, int want)
{
    if (want > g_n) want = g_n;
    for (int i = 0; i < want; i++) {
        int pos = (want == 1) ? 0 : (int)((long long)i * (g_n - 1) / (want - 1));
        keys[i] = g_tot[pos];            /* evenly spaced ranks */
    }
    return want;
}

static int make_fail_keys(int *keys, int want)
{
    int mn = g_tot[0], mx = g_tot[g_n - 1], range = mx - mn + 1, cnt = 0;
    char *present = calloc(range, 1);
    int *missing = malloc(sizeof(int) * (range + 1)), nm = 0;
    for (int i = 0; i < g_n; i++) present[g_tot[i] - mn] = 1;
    for (int v = 0; v < range; v++) if (!present[v]) missing[nm++] = mn + v;
    int inside = want - 2; if (inside > nm) inside = nm;
    for (int i = 0; i < inside; i++) {
        int pos = (inside == 1) ? 0 : (int)((long long)i * (nm - 1) / (inside - 1));
        keys[cnt++] = missing[pos];     /* absent totals inside [min,max] */
    }
    keys[cnt++] = mn - 1;               /* below the minimum */
    keys[cnt++] = mx + 1;               /* above the maximum */
    free(present); free(missing);
    return cnt;
}

/* ---------------- data description ---------------- */
static void describe_data(void)
{
    int n = g_n, mn = g_tot[0], mx = g_tot[n-1];
    double mean = 0, var = 0, dev = 0;
    int distinct = 1, run = 1, maxdup = 1;
    for (int i = 0; i < n; i++) mean += g_tot[i];
    mean /= n;
    for (int i = 0; i < n; i++) var += (g_tot[i] - mean) * (g_tot[i] - mean);
    var /= n;
    for (int i = 1; i < n; i++) {
        if (g_tot[i] != g_tot[i-1]) { distinct++; run = 1; } else { run++; if (run > maxdup) maxdup = run; }
    }
    if (mx > mn)
        for (int i = 0; i < n; i++) {
            double d = fabs((double)(g_tot[i] - mn) / (mx - mn) - (n > 1 ? (double)i / (n - 1) : 0));
            if (d > dev) dev = d;
        }
    printf("[Data]\n");
    printf("Students: %d | Total score: min=%d max=%d mean=%.2f median=%d stddev=%.2f\n",
           n, mn, mx, mean, g_tot[n/2], sqrt(var));
    printf("Distinct totals: %d | Max duplicates for one total: %d\n", distinct, maxdup);
    printf("Max deviation from a uniform (linear) distribution: %.3f\n", dev);
    {
        int bins = 10, h[10] = {0}, hmax = 1;
        for (int i = 0; i < n; i++) {
            int b = (mx == mn) ? 0 : (int)((long long)(g_tot[i] - mn) * bins / (mx - mn + 1));
            h[b]++;
        }
        for (int b = 0; b < bins; b++) if (h[b] > hmax) hmax = h[b];
        printf("Histogram of total score (10 equal-width bins):\n");
        for (int b = 0; b < bins; b++) {
            int lo = mn + (int)((long long)b * (mx - mn + 1) / bins);
            int hi = mn + (int)((long long)(b + 1) * (mx - mn + 1) / bins) - 1;
            printf("  %4d-%4d | %5d ", lo, hi, h[b]);
            for (int s = 0; s < h[b] * 40 / hmax; s++) putchar('#');
            putchar('\n');
        }
    }
    printf("\n");
}

/* ---------------- main ---------------- */
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ) {            /* remove -v from the argument list */
        if (strcmp(argv[i], "-v") == 0) {
            g_verbose = 1;
            for (int j = i; j < argc - 1; j++) argv[j] = argv[j + 1];
            argc--;
        } else i++;
    }
    const char *path = (argc > 1) ? argv[1] : "students.csv";
    int *succ, *fail, *all, ns, nf, nk;
    int m_start = 5, m_step = 5, m_max;

    if (!read_csv(path) || g_n < 2) { fprintf(stderr, "Not enough data.\n"); return 1; }
    qsort(g_st, g_n, sizeof(Student), qsort_cmp);           /* ascending by total */
    g_tot = malloc(sizeof(int) * g_n);
    for (int i = 0; i < g_n; i++) g_tot[i] = g_st[i].total;

    /* default sweep: up to about 2.2*sqrt(n) (at least 200) so the cost rises again after the optimum */
    m_max = (int)(2.2 * sqrt((double)g_n)); if (m_max < 200) m_max = 200;
    if (m_max > g_n) m_max = g_n;
    if (m_max >= 300) { m_start = 10; m_step = 10; }
    if (argc > 2) m_start = atoi(argv[2]);
    if (argc > 3) m_step  = atoi(argv[3]);
    if (argc > 4) m_max   = atoi(argv[4]);
    if (m_start < 1) m_start = 1;
    if (m_step < 1) m_step = 1;
    if (m_max > g_n) m_max = g_n;

    if (g_verbose) describe_data();

    succ = malloc(sizeof(int) * NUM_SUCCESS_KEYS);
    fail = malloc(sizeof(int) * (NUM_FAIL_KEYS + 2));
    all  = malloc(sizeof(int) * (NUM_SUCCESS_KEYS + NUM_FAIL_KEYS + 2));
    ns = make_success_keys(succ, NUM_SUCCESS_KEYS);
    nf = make_fail_keys(fail, NUM_FAIL_KEYS);
    memcpy(all, succ, sizeof(int) * ns);
    memcpy(all + ns, fail, sizeof(int) * nf);
    nk = ns + nf;

    if (g_verbose) printf("Setup: %d success keys + %d fail keys | %d repeats/key x %d trials = %d searches per key\n\n",
           ns, nf, REPEAT_PER_KEY, NUM_TRIALS, REPEAT_PER_KEY * NUM_TRIALS);

    /* ---------- Experiment 1 ---------- */
    verify(binary_search, all, nk, "binary");
    verify(interpolation_search, all, nk, "interpolation");
    measure(binary_search, all, nk);                 /* warm-up */
    measure(interpolation_search, all, nk);
    {
        Result bs = measure(binary_search, all, nk),        is = measure(interpolation_search, all, nk);
        Result bs_s = measure(binary_search, succ, ns),     is_s = measure(interpolation_search, succ, ns);
        Result bs_f = measure(binary_search, fail, nf),     is_f = measure(interpolation_search, fail, nf);

        printf("[Experiment 1]\n");
        printf("%-22s %-16s %s\n", "Method", "Avg.Comparisons", "Avg.Time(ns)");
        printf("------------------------------------------------------\n");
        printf("%-22s %12.2f %14.1f\n", "Binary Search", bs.cmp, bs.ns);
        printf("%-22s %12.2f %14.1f\n", "Interpolation Search", is.cmp, is.ns);
        printf("\n");
        if (g_verbose) {
        printf("(Detail: success vs. failure keys; 'Search' = comparisons before the duplicate scan,\n");
        printf(" 'Dup' = extra comparisons for collecting all students with the same total)\n");
        printf("%-22s %-8s %-8s %-8s %-16s %s\n", "Method", "Case", "Search", "Dup", "Avg.Comparisons", "Avg.Time(ns)");
        printf("---------------------------------------------------------------------------\n");
#define ROW(nm, cs, R) printf("%-22s %-8s %-8.2f %-8.2f %-16.2f %.1f\n", nm, cs, (R).cmp - (R).dup_cmp, (R).dup_cmp, (R).cmp, (R).ns)
        ROW("Binary Search", "success", bs_s);
        ROW("Binary Search", "fail", bs_f);
        ROW("Interpolation Search", "success", is_s);
        ROW("Interpolation Search", "fail", is_f);
        printf("Interpolation / Binary ratio (all keys): comparisons %.2f, time %.2f\n\n",
               is.cmp / bs.cmp, is.ns / bs.ns);
        }
    }

    /* ---------- Experiment 2 ---------- */
    {
        int cnt = 0, best_c = -1, best_t = -1;
        int maxentries = g_n;
        double bc = 1e18, bct = 1e18, bt = 1e18;
        int  *Ms = malloc(sizeof(int) * (m_max + 2));
        Result *R = malloc(sizeof(Result) * (m_max + 2));
        double *B = malloc(sizeof(double) * (m_max + 2));
        double *IT = malloc(sizeof(double) * (m_max + 2));   /* time of the index-table scan only */
        g_imax = malloc(sizeof(int) * maxentries);
        g_ipos = malloc(sizeof(int) * maxentries);

        for (int m = m_start; m <= m_max; m += m_step) {
            double t0, t1;
            /* index building cost (separate from search cost) */
            t0 = now_ns();
            for (int r = 0; r < BUILD_REPEAT; r++) { build_index(g_tot, g_n, m); g_sink += g_imax[0]; }
            t1 = now_ns();
            B[cnt] = (t1 - t0) / BUILD_REPEAT;
            build_index(g_tot, g_n, m);
            verify(index_search, all, nk, "index");
            measure(index_search, all, nk);                 /* warm-up */
            R[cnt] = measure(index_search, all, nk);
            measure(index_scan_only, all, nk);              /* warm-up */
            IT[cnt] = measure(index_scan_only, all, nk).ns;  /* index phase time; in-block time = total - index */
            Ms[cnt] = m;
            if (R[cnt].cmp < bc - 1e-9 || (fabs(R[cnt].cmp - bc) <= 1e-9 && R[cnt].ns < bct)) {
                bc = R[cnt].cmp; bct = R[cnt].ns; best_c = m;
            }
            if (R[cnt].ns < bt) { bt = R[cnt].ns; best_t = m; }
            cnt++;
        }
        printf("[Experiment 2]\n");
        printf("%-15s %-16s %s\n", "Index Size (m)", "Avg.Comparisons", "Avg.Time(ns)");
        printf("------------------------------------------------\n");
        for (int i = 0; i < cnt; i++)
            printf("%-15d %12.2f %14.1f\n", Ms[i], R[i].cmp, R[i].ns);
        if (g_verbose) {
        printf("\n(Detail: index-table scan vs in-block scan, comparisons and time in ns; index build cost separate)\n");
        printf("%-6s %-9s %-10s %-12s %-9s %-11s %-12s %-10s %s\n", "m", "BlockSize", "IndexComp", "InBlockComp", "Total", "IndexTime", "InBlockTime", "TotalTime", "Build(ns)");
        printf("------------------------------------------------------------------\n");
        for (int i = 0; i < cnt; i++) {
            int bsz = (g_n + Ms[i] - 1) / Ms[i];
            double inb = R[i].ns - IT[i]; if (inb < 0) inb = 0;
            printf("%-6d %-9d %-10.2f %-12.2f %-9.2f %-11.1f %-12.1f %-10.1f %.1f\n",
                   Ms[i], bsz, R[i].idx_cmp, R[i].cmp - R[i].idx_cmp, R[i].cmp, IT[i], inb, R[i].ns, B[i]);
        }
        }
        printf("\nBest Index Size : %d\n", best_c);
        if (g_verbose) {
            printf("(lowest avg. comparisons = %.2f)\n", bc);
            printf("Best Index Size by time : %d  (lowest avg. time = %.1f ns)\n", best_t, bt);
            printf("Reference: sqrt(n) = %.1f\n", sqrt((double)g_n));
        }
        free(Ms); free(R); free(B); free(IT);
    }
    free(succ); free(fail); free(all);
    return 0;
}