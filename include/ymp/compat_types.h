#ifndef _YMP1_COMPAT_TYPES_H
#define _YMP1_COMPAT_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__has_include)
#  if __has_include(<glib.h>) && __has_include(<glib-object.h>)
#    include <glib.h>
#    include <glib-object.h>
#    define YMP1_COMPAT_GLIB 1
#  endif
#endif

#ifndef YMP1_COMPAT_GLIB
typedef char gchar;
typedef int gint;
typedef unsigned int guint;
typedef unsigned char guchar;
typedef long glong;
typedef unsigned long gulong;
typedef unsigned long long guint64;
typedef long long gint64;
typedef float gfloat;
typedef double gdouble;
typedef int gboolean;
typedef void *gpointer;
typedef const void *gconstpointer;
typedef size_t gsize;
typedef ptrdiff_t gssize;
typedef uint32_t guint32;
typedef int32_t gint32;
typedef uint8_t guint8;
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
typedef struct { void *g_class; } GTypeInstance;
typedef struct { void *g_type; } GTypeClass;
typedef size_t GType;
typedef void *GParamSpec;
typedef struct { unsigned long data[3]; } GValue;
typedef int GParamFlags;
typedef int GChecksumType;
#define G_TYPE_CHECK_INSTANCE_CAST(obj, type, ctype) ((ctype *) (obj))
#define G_TYPE_CHECK_CLASS_CAST(klass, type, ctype) ((ctype *) (klass))
#define G_TYPE_CHECK_INSTANCE_TYPE(obj, type) (0)
#define G_TYPE_CHECK_CLASS_TYPE(klass, type) (0)
#define G_TYPE_INSTANCE_GET_CLASS(obj, type, ctype) ((ctype *) 0)
#define G_GNUC_CONST
#define G_DEFINE_AUTOPTR_CLEANUP_FUNC(a, b)
#define G_BEGIN_DECLS
#define G_END_DECLS
#else
#  ifndef G_DEFINE_AUTOPTR_CLEANUP_FUNC
#    define G_DEFINE_AUTOPTR_CLEANUP_FUNC(a, b)
#  endif
#endif

#endif
