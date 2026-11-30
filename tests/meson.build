# One GTest executable per module.
test_modules = [
  'config',
  'login',
  'tiles',
]
foreach test_module : test_modules
  test_executable = executable(
    'test-' + test_module,
    'test-' + test_module + '.c',
    dependencies: core_dependency,
  )
  test(
    test_module,
    test_executable,
    args: ['--tap'],
    protocol: 'tap',
    env: {'G_TEST_SRCDIR': meson.current_source_dir()},
  )
endforeach

# For lightdm --test-mode: a LightDM config and a greeter entry for the build-tree binary.
# The greeter reads test-greeter.conf from this directory, if you put one there.
test_mode_config = configuration_data()
test_mode_config.set('TEST_DIRECTORY', meson.current_build_dir())
test_mode_config.set('SOURCE_DIRECTORY', meson.project_source_root())
test_mode_config.set('GREETER_PATH', meson.project_build_root() / meson.project_name())
configure_file(
  input: 'lightdm-test.conf.in',
  output: 'lightdm-test.conf',
  configuration: test_mode_config,
)
configure_file(
  input: 'lightdm-tile-greeter-test.desktop.in',
  output: 'lightdm-tile-greeter-test.desktop',
  configuration: test_mode_config,
)
