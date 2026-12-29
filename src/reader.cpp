#include "readerprotocol.h"
#include <QCoreApplication>
#include <QCommandLineParser>

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    QCoreApplication::setApplicationName("nkmonitor-reader");
    QCommandLineParser parser;
    parser.setApplicationDescription("Share local, unprivileged process and system counters with NkMonitor over its own runtime socket. No signals, command lines, arbitrary files, commands or network access. Stop with Ctrl+C.");
    parser.addHelpOption();
    parser.addOption({"serve","Start the foreground read-only reader as your regular user."});
    parser.addOption({"idle-exit","Exit after this many seconds without a request (0 to keep running).","seconds","0"});
    parser.process(app);
    bool ok=false;
    const auto idle=parser.value("idle-exit").toInt(&ok);
    if(!parser.isSet("serve") || !parser.positionalArguments().isEmpty() ||
       !ok || idle<0 || idle>86400)parser.showHelp(2);
    const int result=Reader::serve(idle);
    if(result)qWarning("Cannot start reader (%d). Check the user session, socket directory and other running instances.",result);
    return result;
}
