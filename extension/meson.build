conf = configuration_data()
conf.set('uuid', uuid)

configure_file(
  input: 'metadata.json.in',
  output: 'metadata.json',
  configuration: conf,
  install_dir: extension_dir,
)

install_data('extension.js', install_dir: extension_dir)
