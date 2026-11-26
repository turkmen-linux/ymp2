# Test files
if get_option('library')
    foreach src : run_command('find', '.', '-type', 'f', '-iname', '*.c',check:true).stdout().strip().split('\n')
        name = src.replace('./','')
        name = name.replace('.c','')
        name = name.replace('/','_')
        executable(name,
            [src]+start,
            link_with: libymp,
            link_args: nostdlib,
        )
    endforeach
endif
if get_option('misc-langs')
    vala_example = custom_target('ymp-vala',
        input: 'ymp.vala',
        output: 'ymp-vala',
        build_by_default: true,
        depends : [libymp],
        command: ['valac',
            '--pkg', 'ymp',
            '--vapidir='+meson.project_source_root()+'/include',
            '-X', '-Wl,-rpath,'+meson.current_build_dir()+'/..',
            '-X', '-lymp',
            '-X', '-L'+meson.current_build_dir()+'/../',
            '-X', '-I'+meson.project_source_root()+'/include',
            '@INPUT@',
            '--output=@OUTPUT@'
        ]
    )
    cpp_example = custom_target('ymp-cpp',
        input: 'ymp.cpp',
        output: 'ymp-cpp',
        build_by_default: true,
        depends : [libymp],
        command: ['g++',
            '-I'+meson.project_source_root()+'/include',
            '-Wl,-rpath,'+meson.current_build_dir()+'/..',
            '@INPUT@',
            '-L'+meson.current_build_dir()+'/../',
            '-lymp',
            '-o', '@OUTPUT@'
        ]
    )
endif
