#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct {
    char label[64];
    int kor, eng, math, total;
    int order;
} Student;

extern Student *g_st;
extern int g_n;
extern int g_verbose;

static int qsort_cmp(const void *x, const void *y)
{
    const Student *a = (const Student *)x;
    const Student *b = (const Student *)y;

    if (a->total != b->total)
        return (a->total > b->total) - (a->total < b->total);

    return (a->order > b->order) - (a->order < b->order);
}

static int parse_int(const char *s, int *out)
{
    char *end;
    long value;

    while (*s == ' ' || *s == '\t' || *s == '"') s++;
    if (!*s) return 0;

    value = strtol(s, &end, 10);
    if (end == s) return 0;

    while (*end == ' ' || *end == '\t' || *end == '"') end++;
    if (*end) return 0;

    *out = (int)value;
    return 1;
}

static int split(char *line, char **fields, int max_fields)
{
    int count = 0;
    fields[count++] = line;

    for (char *p = line; *p && count < max_fields; p++) {
        if (*p == ',') {
            *p = '\0';
            fields[count++] = p + 1;
        }
    }
    return count;
}

static void to_lower(char *dst, const char *src, size_t cap)
{
    size_t i = 0;
    for (; src[i] && i + 1 < cap; i++)
        dst[i] = (char)tolower((unsigned char)src[i]);
    dst[i] = '\0';
}

static int has_any(const char *s, const char *a, const char *b)
{
    char lower[256];
    to_lower(lower, s, sizeof lower);
    return strstr(s, a) != NULL || strstr(lower, b) != NULL;
}

int read_csv(const char *path)
{
    FILE *fp = fopen(path, "r");
    char line[2048], *fields[64];
    int col_kor = -1, col_eng = -1, col_math = -1;
    int capacity = 256, line_no = 0, skipped = 0;

    if (!fp) {
        fprintf(stderr, "Cannot open %s\n", path);
        return 0;
    }

    g_st = (Student *)malloc(sizeof(Student) * capacity);
    if (!g_st) {
        fclose(fp);
        fprintf(stderr, "Memory allocation failed.\n");
        return 0;
    }

    while (fgets(line, sizeof line, fp)) {
        int nf, kor, eng, math, tk, te, tm;
        char *p = line;
        size_t length;

        line_no++;

        if (line_no == 1 &&
            (unsigned char)p[0] == 0xEF &&
            (unsigned char)p[1] == 0xBB &&
            (unsigned char)p[2] == 0xBF)
            p += 3;

        length = strlen(p);
        while (length && (p[length - 1] == '\n' || p[length - 1] == '\r'))
            p[--length] = '\0';

        if (!length) continue;

        nf = split(p, fields, 64);

        tk = (col_kor >= 0) ? col_kor : nf - 3;
        te = (col_eng >= 0) ? col_eng : nf - 2;
        tm = (col_math >= 0) ? col_math : nf - 1;

        if (tk < 0 || tk >= nf || te < 0 || te >= nf ||
            tm < 0 || tm >= nf ||
            !parse_int(fields[tk], &kor) ||
            !parse_int(fields[te], &eng) ||
            !parse_int(fields[tm], &math)) {

            if (g_n == 0 && col_kor < 0) {
                for (int i = 0; i < nf; i++) {
                    if (has_any(fields[i], "국어", "korean") ||
                        has_any(fields[i], "국어", "kor"))
                        col_kor = i;
                    else if (has_any(fields[i], "영어", "english") ||
                             has_any(fields[i], "영어", "eng"))
                        col_eng = i;
                    else if (has_any(fields[i], "수학", "math"))
                        col_math = i;
                }

                if (!(col_kor >= 0 && col_eng >= 0 && col_math >= 0))
                    col_kor = col_eng = col_math = -1;
            }

            skipped++;
            continue;
        }

        if (g_n == capacity) {
            Student *temp;
            capacity *= 2;
            temp = (Student *)realloc(g_st, sizeof(Student) * capacity);
            if (!temp) {
                free(g_st);
                g_st = NULL;
                g_n = 0;
                fclose(fp);
                fprintf(stderr, "Memory allocation failed.\n");
                return 0;
            }
            g_st = temp;
        }

        Student *student = &g_st[g_n];
        student->label[0] = '\0';

        for (int i = 0; i < nf; i++) {
            if (i == tk || i == te || i == tm) continue;

            if (strlen(student->label) + strlen(fields[i]) + 2 <
                sizeof student->label) {
                if (student->label[0]) strcat(student->label, " ");
                strcat(student->label, fields[i]);
            }
        }

        student->kor = kor;
        student->eng = eng;
        student->math = math;
        student->total = kor + eng + math;
        student->order = g_n++;
    }

    fclose(fp);

    if (skipped && g_verbose)
        printf("(skipped %d non-data line(s), e.g. header)\n", skipped);

    return g_n;
}

void sort_students(void)
{
    qsort(g_st, g_n, sizeof(Student), qsort_cmp);
}

void copy_totals(int *totals)
{
    for (int i = 0; i < g_n; i++)
        totals[i] = g_st[i].total;
}
