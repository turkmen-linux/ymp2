arch = run_command(['uname', '-m'], check:true).stdout().strip()
debarch = arch
if arch == 'x86_64'
    debarch = 'amd64'
elif arch == 'aarch64'
    debarch = 'arm64'
endif
libdir = get_option('libdir')
if not libdir.startswith('/')
    libdir = get_option('prefix') / libdir
endif
bindir = get_option('bindir')
if not bindir.startswith('/')
    bindir = get_option('prefix') / bindir
endif
cfg = {
    'VERSION': meson.project_version(),
    'ARCH': arch,
    'DEBARCH': debarch,
    'BUILD_TARGET': arch,
    'DISTRO': 'turkmen',
    'BUILD_DIR': '/tmp/ymp-build/',
    'DISTRODIR': '/lib/turkmen',
    'PLUGINDIR': get_option('plugindir'),
    'LIBDIR': libdir,
    'PREFIX': get_option('prefix'),
    'STORAGE': '/var/lib/ymp/',
  }
foreach src : run_command('find', '..', '-type', 'f', '-iname', '*.in',check:true).stdout().strip().split('\n')
    name = src.split('/')[-1]
    configure_file(
      input: src,
      output: name.replace('.in',''),
      configuration: cfg
)
endforeach
run_command(meson.get_compiler('c'), 'scripts/obj.s','-c','-o', meson.current_build_dir()/'empty.o',check:true)
if get_option('startfiles')
    run_command(meson.get_compiler('c'), '../src/start/' + arch + '.s', '-c', '-o',
                meson.current_build_dir() / ('start-' + arch + '.o'), check:true)
endif
srcs += [meson.current_source_dir()/'scripts'/'obj.s']
add_project_arguments('-I'+meson.current_build_dir(), '-pthread',  language: 'c')
# install data files
data = {
    meson.current_build_dir()+'/ymp.pc': get_option('libdir')/ 'pkgconfig',
    'assets/application-x-ymp.svg'    : get_option('prefix')/ 'share/icons/hicolor/scalable/mimetypes',
    'assets/ymp-mime.xml'              : get_option('prefix') / 'share/mime/packages/',
    meson.current_build_dir() / 'empty.o': get_option('libdir'),
    'assets/org.turkman.ymp.extract.desktop' : get_option('prefix')/ 'share/applications',
    'resources/debian-names.yaml'      : get_option('prefix')/ 'etc',
    meson.current_build_dir()+'/gcc-ymp' : bindir,
    meson.current_build_dir()+'/g++-ymp' : bindir,
    'scripts/git-ymp'                  : bindir,
    'scripts/ympstrap'                 : bindir
}

foreach src, target : data
    if src.endswith('gcc-ymp') or src.endswith('g++-ymp') or src == 'scripts/git-ymp' or src == 'scripts/ympstrap'
        install_data(src, install_dir : target, install_mode : 'rwxr-xr-x')
    else
        install_data(src, install_dir : target)
    endif
endforeach

install_data('assets/ymp.bash-completion',
    install_dir : get_option('prefix') / 'share/bash-completion/completions',
    rename : 'ymp')

if get_option('startfiles')
    install_data(meson.current_build_dir() / ('start-' + arch + '.o'),
        install_dir : libdir)
endif
