#include <fcntl.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QSocketNotifier>
#include <csignal>
#include <cstdio>

#include "daemon/assignments.hpp"
#include "daemon/buffer.hpp"
#include "daemon/console.hpp"
#include "daemon/extras.hpp"
#include "daemon/graph.hpp"
#include "daemon/server.hpp"
#include "protocol/paths.hpp"

int main(int argc, char** argv) {
    // Blocked before any thread starts, so only the notifier below ever sees them.
    sigset_t quitSignals;
    sigemptyset(&quitSignals);
    sigaddset(&quitSignals, SIGINT);
    sigaddset(&quitSignals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &quitSignals, nullptr);

    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    if (args == QStringList{"--version"}) {
        puts("eightbusd " EIGHTBUS_VERSION);
        return 0;
    }
    if (!args.isEmpty() && args != QStringList{"--cleanup"}) {
        fputs("usage: eightbusd [--cleanup | --version]\n", stderr);
        return 2;
    }
    const QString runtime = eightbus::runtimeDir();
    if (runtime.isEmpty()) {
        fputs("eightbusd: XDG_RUNTIME_DIR is not set\n", stderr);
        return 1;
    }
    QDir().mkpath(runtime);
    QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // The kernel drops this lock when the process ends, however it ends.
    const int lock = open((runtime + "/lock").toUtf8().constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
        fputs("eightbusd: already running\n", stderr);
        return 1;
    }
    if (!args.isEmpty()) {
        const int removed = eightbus::Graph::cleanup();
        if (removed < 0) fputs("eightbusd: PipeWire is not running\n", stderr);
        else printf("removed %d leftover device(s)\n", removed);
        return removed < 0 ? 1 : 0;
    }

    eightbus::Engine engine;
    eightbus::Graph graph(engine);
    eightbus::Console console(engine, graph, eightbus::statePath(), eightbus::scenesPath());
    eightbus::Extras extras(engine, graph, console);
    eightbus::Assignments assignments(graph, eightbus::assignmentsPath());
    eightbus::BufferRequest buffer(QFileInfo(eightbus::statePath()).absolutePath() + "/settings.json", qgetenv("EIGHTBUS_QUANTUM"));
    graph.requestBuffer(buffer.frames());
    eightbus::Server server(console, graph, extras, assignments, buffer, engine.meters());
    if (!server.listen(eightbus::socketPath())) {
        fprintf(stderr, "eightbusd: cannot open the control socket: %s\n", qPrintable(server.errorString()));
        return 1;
    }
    const int fd = signalfd(-1, &quitSignals, SFD_NONBLOCK | SFD_CLOEXEC);
    QSocketNotifier stop(fd, QSocketNotifier::Read);
    const auto finish = [&] {
        stop.setEnabled(false);
        console.save();
        extras.stopRecording();  // before the sound it records is taken away
        graph.shutdown();
        app.quit();
    };
    QObject::connect(&stop, &QSocketNotifier::activated, &app, finish);
    QObject::connect(&server, &eightbus::Server::stopRequested, &app, finish, Qt::QueuedConnection);
    graph.start();
    return app.exec();
}
