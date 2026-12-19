project(
  'ymp', 'c',
  version: run_command(
          ['bash', '-c', 'head -n 1 debian/changelog | sed "s/.*(//g;s/).*//g"']
          , check:true
      ).stdout().strip()
)

architecture = run_command('uname', '-m', check:true).stdout().strip()

add_project_arguments('-Wno-unused-command-line-argument',  language: 'c') # for clang

if not get_option('debug')
    add_project_arguments('-DNDEBUG',  language: 'c')
else
    add_project_arguments('-Wall', '-Wextra', '-Werror',  language: 'c')
endif

srcs = []
l_args = []
lib_l_args = []
deps = [
    dependency('libarchive', required:true),
    dependency('libcurl', required:true),
    dependency('openssl', required:true),
    dependency('ncurses', required:true)
]

start = [meson.current_source_dir()+'/src/start/'+architecture+'.s']
nostdlib = ['-nostdlib', '-lc']
if not get_option('startfiles')
    start = []
    nostdlib = []
endif

subdir('src')
subdir('data')

if get_option('build_plugins')
    add_project_arguments('-DPLUGIN_SUPPORT', language: 'c')
endif

if get_option('musl')
    add_project_arguments('-DMUSL', language: 'c')
    start = []
    nostdlib = []
endif

l_args +=  ['-flto'] + nostdlib

subdir('po')

if get_option('library')
    # Main library
    libymp = library('ymp', srcs, dependencies: deps, c_args: ['-Dinvisible=extern'], link_args: l_args + lib_l_args, install: true)
    executable('ymp-cli', ['src/core/cli.c']+start, c_args: ['-Dymp_main=main'], link_with: libymp, link_args: l_args, install: true)
    # Install public headers, keeping the include/ subdirectory structure
    foreach header : run_command('find', 'include', '-type', 'f', '-name', '*.h', check: true).stdout().strip().split('\n')
        install_data(header, install_dir: get_option('includedir') / 'ymp' / header.split('/')[1])
    endforeach
    install_data('include/ymp.vapi', install_dir: get_option('prefix') / 'share/vala/vapi')
else
    # single binary
    executable('ymp-cli', srcs+start, dependencies: deps, c_args: ['-Dymp_main=main', '-Dinvisible=extern'], link_args: l_args + lib_l_args, install: true)
endif


# Compatibility command names used for the CLI and shell entry points.
install_symlink('ymp', pointing_to: 'ymp-cli', install_dir: get_option('bindir'))
install_symlink('ympsh', pointing_to: 'ymp-cli', install_dir: get_option('bindir'))

# Misc
if get_option('examples')
    subdir('examples')
endif
if get_option('plugins')
    subdir('plugin')
endif
if get_option('docs')
    subdir('docs')
endif

