sources = files(
  'main.cc',
  'models/account.cc',
  'core/credential-store.cc',
  'core/mime.cc',
  'core/imap-client.cc',
  'core/smtp-client.cc',
  'core/mail-service.cc',
  'ui/application.cc',
  'ui/setup-wizard.cc',
  'ui/main-window.cc',
  'ui/folder-pane.cc',
  'ui/message-list.cc',
  'ui/message-view.cc',
  'ui/composer-window.cc',
  'ui/settings-window.cc',
  'util/util.cc',
)

executable('ariamail', sources,
  include_directories : include_directories('.'),
  dependencies : [gtkmm, libetpan, libsecret, glib],
  install : true,
)