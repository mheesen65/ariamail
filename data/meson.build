install_data('org.ariamail.desktop',
  install_dir : get_option('datadir') / 'applications')

install_data('org.ariamail.metainfo.xml',
  install_dir : get_option('datadir') / 'metainfo')

install_data('org.ariamail.gschema.xml',
  install_dir : get_option('datadir') / 'glib-2.0' / 'schemas')

# Compile the schema into the build tree so the app is usable uninstalled.
gnome.compile_schemas(build_by_default : true)

install_data('icons/hicolor/scalable/apps/org.ariamail.svg',
  install_dir : get_option('datadir') / 'icons/hicolor/scalable/apps')