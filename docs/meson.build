# Doxygen configuration
doxygen = find_program('doxygen', required: false)

install_data(
    ['index.md', 'operations.md', 'configuration.md', 'ympbuild.md',
     'ympfile.md', 'ympshell.md', 'sysconf.md', 'libymp.md', 'plugin.md'],
    install_dir: get_option('datadir') / 'doc' / meson.project_name()
)

if doxygen.found()
  configure_file(
    input: 'Doxyfile.in',
    output: 'Doxyfile',
    configuration: {
      'OUTPUT': meson.current_build_dir(),
      'INPUT': meson.current_source_dir() + ' ' + meson.project_source_root() / 'include',
    }
  )
  doxygen_target = custom_target('doxygen',
      command: ['sh', '-c',
        '"$2" "$3" && touch "$1/doxygen.stamp"',
        'doxygen',
        meson.current_build_dir(),
        doxygen.full_path(),
        meson.current_build_dir() + '/Doxyfile'],
      output: 'doxygen.stamp',
      build_by_default: true
  )
endif
