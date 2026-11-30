# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 Paul Faulkner

project(
  'lightdm-tile-greeter',
  'c',
  version: '0.1.0',
  license: 'GPL-3.0-or-later',
  meson_version: '>= 1.7',
  default_options: [
    'c_std=gnu17',
    'warning_level=2',
    'werror=true',
    'buildtype=debugoptimized',
    # LightDM reads its config from /etc whatever the prefix: docs/installation.md
    'sysconfdir=/etc',
  ],
)

compiler = meson.get_compiler('c')

house_warning_flags = [
  '-Wshadow',
  '-Wformat=2',
  '-Wformat-security',
  '-Wstrict-prototypes',
  '-Wmissing-prototypes',
  '-Wold-style-definition',
  '-Wundef',
  '-Wcast-align',
  '-Wwrite-strings',
  '-Wnull-dereference',
  '-Wimplicit-fallthrough',
  '-Wswitch',
  '-Wpointer-arith',
  '-Wdate-time',
]
add_project_arguments(compiler.get_supported_arguments(house_warning_flags), language: 'c')

# GLib 2.84 is Debian 13's. MAX_ALLOWED makes newer API a build error.
add_project_arguments(
  '-DG_LOG_DOMAIN="@0@"'.format(meson.project_name()),
  '-DGETTEXT_PACKAGE="@0@"'.format(meson.project_name()),
  '-DGLIB_VERSION_MIN_REQUIRED=GLIB_VERSION_2_84',
  '-DGLIB_VERSION_MAX_ALLOWED=GLIB_VERSION_2_84',
  '-DGDK_VERSION_MIN_REQUIRED=GDK_VERSION_3_24',
  '-DGDK_VERSION_MAX_ALLOWED=GDK_VERSION_3_24',
  language: 'c',
)

glib_dependency = dependency('glib-2.0', version: '>= 2.84')
gobject_dependency = dependency('gobject-2.0', version: '>= 2.84')
gio_dependency = dependency('gio-2.0', version: '>= 2.84')
gtk_dependency = dependency('gtk+-3.0', version: '>= 3.24')
lightdm_dependency = dependency('liblightdm-gobject-1', version: '>= 1.32')

prefix_path = get_option('prefix')
sbin_path = prefix_path / get_option('sbindir')
data_path = prefix_path / get_option('datadir')
config_directory_path = prefix_path / get_option('sysconfdir') / 'lightdm'

build_config = configuration_data()
build_config.set_quoted('PROJECT_NAME', meson.project_name())
build_config.set_quoted('PROJECT_VERSION', meson.project_version())
build_config.set_quoted('CONFIG_DIRECTORY', config_directory_path)
build_config.set_quoted('DATADIR', data_path)
configure_file(output: 'build-config.h', configuration: build_config)
build_config_include = include_directories('.')

core_base_dependencies = [glib_dependency, gobject_dependency, gio_dependency]

# Everything but main.c and the GTK and LightDM code, so tests link the same logic.
core_sources = files(
  'src/backend-demo.c',
  'src/backend.c',
  'src/config.c',
  'src/login.c',
  'src/power-action.c',
  'src/tiles.c',
)
core_library = static_library(
  'core',
  core_sources,
  dependencies: core_base_dependencies,
  include_directories: build_config_include,
)
core_dependency = declare_dependency(
  link_with: core_library,
  include_directories: [build_config_include, include_directories('src')],
  dependencies: core_base_dependencies,
)

gnome = import('gnome')
resources = gnome.compile_resources(
  'resources',
  'data/resources.gresource.xml',
  source_dir: 'data',
  c_name: 'greeter_resources',
)

ui_sources = files(
  'src/backend-lightdm.c',
  'src/main.c',
  'src/ui-power.c',
  'src/ui-prompt.c',
  'src/ui-style.c',
  'src/ui-tile.c',
  'src/ui-window.c',
)

executable(
  meson.project_name(),
  ui_sources,
  resources,
  dependencies: [core_dependency, gtk_dependency, lightdm_dependency],
  install: true,
  install_dir: get_option('sbindir'),
)

desktop_config = configuration_data()
desktop_config.set('GREETER_PATH', sbin_path / meson.project_name())
configure_file(
  input: 'data' / meson.project_name() + '.desktop.in',
  output: meson.project_name() + '.desktop',
  configuration: desktop_config,
  install: true,
  install_dir: get_option('datadir') / 'xgreeters',
)

install_data(
  'data' / meson.project_name() + '.conf.sample',
  install_dir: get_option('datadir') / meson.project_name(),
)

subdir('tests')
