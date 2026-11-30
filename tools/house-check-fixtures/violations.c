/* house-check fixture: each "expect:" comment names a rule that must match once. Never built. */
#include <glib.h>
#include <stdlib.h>
#include <string.h>

static gboolean
fallible(const gchar *path, GError **error)
{
    return g_file_test(path, G_FILE_TEST_EXISTS) || (error == NULL);
}

static int
return_from_for(int limit)
{
    for (int counter = 0; counter < limit; counter++) {
        if (counter == 3) {
            return counter; /* expect: return_in_loop */
        }
    }
    return -1;
}

static int
return_from_while(int limit)
{
    int counter = 0;
    while (counter < limit) {
        return counter; /* expect: return_in_loop */
    }
    return -1;
}

static int
return_from_do(int limit)
{
    int counter = 0;
    do {
        return counter; /* expect: return_in_loop */
    } while (counter < limit);
}

static void
jump(int value)
{
    if (value > 0) {
        goto done; /* expect: goto */
    }
done:
    g_message("done");
}

static void
banned(char *target, const char *source)
{
    strcpy(target, source);        /* expect: banned_function */
    g_message("%d", atoi(source)); /* expect: banned_function */
}

static void
leave(void)
{
    exit(EXIT_FAILURE); /* expect: exit_outside_main */
}

static void
swallow(void)
{
    fallible("/tmp", NULL); /* expect: null_gerror */
}

int
main(void)
{
    return return_from_for(5) + return_from_while(5) + return_from_do(5);
}
