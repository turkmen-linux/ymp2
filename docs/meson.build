# Doxygen configuration
doxygen = find_program('doxygen', required: false)
dot = find_program('dot', required: false)

install_data(
    ['index.md', 'operations.md', 'configuration.md', 'ympbuild.md',
     'ympfile.md', 'ympshell.md', 'sysconf.md', 'libymp.md', 'plugin.md'],
    install_dir: get_option('datadir') / 'doc' / meson.project_name()
)

if doxygen.found()
  # Document the public API headers together with the Markdown guides. Internal
  # implementation, plugins, and example programs are intentionally excluded.
  doxygen_input = ' '.join([
    meson.current_source_dir(),
    meson.project_source_root() / 'include',
    meson.project_source_root() / 'Readme.md',
    meson.project_source_root() / 'LICENSE.md',
  ])
  configure_file(
    input: 'Doxyfile.in',
    output: 'Doxyfile',
    configuration: {
      'PROJECT_NAME': meson.project_name(),
      'PROJECT_VERSION': meson.project_version(),
      'OUTPUT': meson.current_build_dir(),
      'INPUT': doxygen_input,
      'MAINPAGE': meson.current_source_dir() / 'index.md',
      'HAVE_DOT': dot.found() ? 'YES' : 'NO',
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
