/* house-check fixture: house-style code, and allowed exceptions. Nothing may match. Never built. */
#include <glib.h>
#include <stdlib.h>

static gboolean
fallible(const gchar *path, GError **error)
{
    return g_file_test(path, G_FILE_TEST_EXISTS) || (error == NULL);
}

static int
find_first(const int *values, int count, int wanted)
{
    g_return_val_if_fail(values != NULL, -1);

    int position = -1;
    for (int value_index = 0; value_index < count; value_index++) {
        if (values[value_index] == wanted) {
            position = value_index;
            break;
        }
    }
    return position;
}

static gboolean
check(const gchar *path)
{
    g_autoptr(GError) local_error = NULL;
    gboolean is_ok = fallible(path, &local_error);
    if (!is_ok) {
        g_warning("Can't check %s: %s", path, local_error->message);
    }
    return is_ok;
}

static void
best_effort(void)
{
    /* house-allow: null_gerror -- fixture for the allow comment on the line above */
    fallible("/tmp", NULL);
    fallible("/tmp", NULL); /* house-allow: null_gerror -- fixture for the same-line form */
}

int
main(void)
{
    static const int VALUES[] = {4, 8, 15};
    best_effort();
    if (!check("/tmp")) {
        exit(EXIT_FAILURE);
    }
    return find_first(VALUES, G_N_ELEMENTS(VALUES), 8) >= 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
