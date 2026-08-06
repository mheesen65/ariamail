project('ariamail', 'cpp',
  version : '1.0.0',
  license : 'MIT',
  default_options : [
    'cpp_std=c++17',
    'warning_level=2',
  ],
  meson_version : '>= 1.1',
)

gnome = import('gnome')

gtkmm     = dependency('gtkmm-4.0', version : '>= 4.14')
libetpan  = dependency('libetpan',   version : '>= 1.9')
libsecret = dependency('libsecret-1', version : '>= 0.20')
glib      = dependency('glib-2.0',   version : '>= 2.66')

# -Wno-unused-parameter keeps the signal-handling boilerplate readable without
# dragging in every callback parameter that GTK requires but we don't use.
add_project_arguments('-Wno-unused-parameter', language : 'cpp')

subdir('src')
subdir('data')

# Recompile GSettings schemas, refresh the icon cache and update the desktop
# database after install so the app appears immediately and its settings work.
gnome.post_install(
  glib_compile_schemas   : true,
  gtk_update_icon_cache   : true,
  update_desktop_database : true,
)