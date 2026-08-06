#include "ui/application.hh"

int main(int argc, char** argv) {
  auto app = aria::Application::create();
  return app->run(argc, argv);
}