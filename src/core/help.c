#include <stdio.h>
#include <stdlib.h>

#include <core/help.h>
#include <core/logger.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/string.h>

// Function to create a new Help structure
visible Help *help_new() {
    // Allocate memory for the Help structure
    Help *h = calloc(1, sizeof(Help));
    if (h == NULL) {
        print(_("Memory allocation failed for Help structure.\n"));
        return NULL;
    }

    // Initialize current parameter count and maximum capacity
    h->cur = 0;
    h->max = 32;

    // Allocate memory for the parameters array
    h->parameters = calloc(h->max, sizeof(char *));
    if (h->parameters == NULL) {
        print(_("Memory allocation failed for parameters array.\n"));
        free(h);
        return NULL;
    }

    return h;  // Return the newly created Help structure
}

visible void help_unref(Help *h) {
    if (!h) {
        return;
    }
    for (size_t i = 0; i < h->cur; i++) {
        free(h->parameters[i]);
    }
    free(h->parameters);
    free(h);
}

// Function to add a string to the Help structure
visible void help_add_string(Help *h, const char *string) {
    // Check if the current count has reached the maximum capacity
    if (!h || !string) {
        return;
    }
    if (h->cur >= h->max) {
        // Increase the maximum capacity by 32
        size_t new_max = h->max + 32;
        // Reallocate into a temporary so a failure keeps the old buffer intact.
        char **params = realloc(h->parameters, new_max * sizeof(char *));
        if (params == NULL) {
            print(_("Memory reallocation failed for parameters array.\n"));
            return;
        }
        h->parameters = params;
        h->max = new_max;
    }

    // Duplicate the string and store it in the parameters array
    h->parameters[h->cur] = strdup(string);
    if (h->parameters[h->cur] == NULL) {
        print(_("String duplication failed for: %s\n"), string);
        return;
    }

    // Increment the current parameter count
    h->cur++;
}

// Function to add a parameter with its description to the Help structure
visible void help_add_parameter(Help *h, const char *name, const char *description) {
    // Log the name and description for debugging purposes
    debug("name: %s, desc: %s\n", name, description);

    // Build a formatted string combining the name and description, and add it to the Help structure
    char *string = build_string("%s : %s", name, description);
    help_add_string(h, (const char *) string);
    free(string);
}
