#include "mainwindow.h"
#include "fileparser.h"

#include <QCloseEvent>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>
#include <QVBoxLayout>

#include <QtConcurrent/QtConcurrentRun>

MainWindow::MainWindow(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
    setupThread();
    setBusy(false);
    log(QStringLiteral("[GUI] GUI-поток: %1. Рабочий поток создан отдельно.")
        .arg(reinterpret_cast<quintptr>(QThread::currentThreadId()), 0, 16));
}

MainWindow::~MainWindow()
{
    shutdownThread();
    qDebug() << "[GUI] MainWindow уничтожено";
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("Парсер файла в отдельном потоке — QThread + moveToThread"));
    resize(760, 640);

    m_rootLayout = new QVBoxLayout(this);
    m_rootLayout->setContentsMargins(12, 12, 12, 12);
    m_rootLayout->setSpacing(8);

    m_pathRow = new QHBoxLayout();
    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setPlaceholderText(QStringLiteral("Путь к текстовому файлу (>10 МБ)"));
    m_browseBtn = new QPushButton(QStringLiteral("Обзор..."), this);
    m_genBtn = new QPushButton(QStringLiteral("Создать тестовый файл (~13 МБ)"), this);
    m_pathRow->addWidget(m_pathEdit, 1);
    m_pathRow->addWidget(m_browseBtn);
    m_pathRow->addWidget(m_genBtn);
    m_rootLayout->addLayout(m_pathRow);

    m_btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton(QStringLiteral("Старт"), this);
    m_cancelBtn = new QPushButton(QStringLiteral("Отмена"), this);
    m_snapshotBtn = new QPushButton(QStringLiteral("Снимок топ-слов (QMutex)"), this);
    m_btnRow->addWidget(m_startBtn);
    m_btnRow->addWidget(m_cancelBtn);
    m_btnRow->addWidget(m_snapshotBtn);
    m_btnRow->addStretch();
    m_rootLayout->addLayout(m_btnRow);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_rootLayout->addWidget(m_progress);

    m_probeEdit = new QLineEdit(this);
    m_probeEdit->setPlaceholderText(
        QStringLiteral("Печатайте здесь во время парсинга — интерфейс не замерзает"));
    m_rootLayout->addWidget(m_probeEdit);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_rootLayout->addWidget(m_status);

    m_result = new QPlainTextEdit(this);
    m_result->setReadOnly(true);
    m_result->setPlaceholderText(QStringLiteral("Топ слов появится здесь"));
    m_rootLayout->addWidget(m_result, 1);

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumHeight(120);
    m_rootLayout->addWidget(m_log);

    // Соединения
    connect(m_browseBtn, &QPushButton::clicked, this, &MainWindow::browseFile);
    connect(m_genBtn, &QPushButton::clicked, this, &MainWindow::generateSample);
    connect(m_startBtn, &QPushButton::clicked, this, &MainWindow::startTask);
    connect(m_cancelBtn, &QPushButton::clicked, this, &MainWindow::cancelTask);
    connect(m_snapshotBtn, &QPushButton::clicked, this, &MainWindow::showSnapshot);
}

void MainWindow::setupThread()
{
    m_thread = new QThread(this);      // QThread живёт в GUI-потоке
    m_parser = new FileParser();       // БЕЗ родителя!
    m_parser->moveToThread(m_thread);  // перенос привязки worker в рабочий поток

    // Сигналы worker'а -> слоты GUI (queued, т.к. разные потоки)
    connect(m_parser, &FileParser::progressChanged, this, &MainWindow::onProgress);
    connect(m_parser, &FileParser::finished, this, &MainWindow::onFinished);
    connect(m_parser, &FileParser::errorOccurred, this, &MainWindow::onError);
    connect(m_parser, &FileParser::cancelled, this, &MainWindow::onCancelled);

    // Запуск задачи сигналом (межпоточное соединение)
    connect(this, &MainWindow::startParsing, m_parser, &FileParser::parse);

    // Корректное удаление worker'а при завершении потока
    connect(m_thread, &QThread::finished, m_parser, &QObject::deleteLater);

    m_thread->start();
    qDebug() << "[GUI] Рабочий поток запущен";
}

void MainWindow::shutdownThread()
{
    if (m_parser)
        m_parser->cancel();       // попросить остановиться (потокобезопасно)
    if (m_thread) {
        m_thread->quit();         // завершить цикл событий рабочего потока
        m_thread->wait(3000);     // дождаться реального завершения
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    shutdownThread();
    QWidget::closeEvent(event);
}

void MainWindow::setBusy(bool busy)
{
    m_running = busy;
    m_startBtn->setEnabled(!busy);
    m_cancelBtn->setEnabled(busy);
    m_snapshotBtn->setEnabled(busy);
    m_browseBtn->setEnabled(!busy);
    m_genBtn->setEnabled(!busy);
    m_pathEdit->setEnabled(!busy);
}

void MainWindow::log(const QString& line)
{
    m_log->appendPlainText(line);
    qDebug().noquote() << line;
}

void MainWindow::browseFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Выберите текстовый файл"), QString(),
        QStringLiteral("Текстовые файлы (*.txt);;Все файлы (*)"));
    if (!path.isEmpty())
        m_pathEdit->setText(path);
}

void MainWindow::generateSample()
{
    // Третий подход: QtConcurrent::run — быстрая задача в пуле потоков.
    m_genBtn->setEnabled(false);
    m_status->setText(QStringLiteral("Генерация файла..."));

    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        const QString path = watcher->result();
        watcher->deleteLater();
        m_genBtn->setEnabled(true);
        if (path.isEmpty()) {
            m_status->setText(QStringLiteral("Не удалось создать файл"));
            return;
        }
        m_pathEdit->setText(path);
        m_status->setText(QStringLiteral("Файл создан: %1").arg(path));
        log(QStringLiteral("[GEN] файл: %1").arg(path));
        });

    watcher->setFuture(QtConcurrent::run([this]() -> QString {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
        const QString path = QDir(dir).filePath(QStringLiteral("big_sample.txt"));

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {};

        QTextStream out(&file);
        static const char* words[] = {
            "apple", "banana", "cherry", "date", "elderberry",
            "fig", "grape", "honeydew", "kiwi", "lemon",
            "яблоко", "банан", "вишня", "финик", "виноград"
        };
        const int wordsCount = int(sizeof(words) / sizeof(words[0]));

        // ~13 МБ: 200 000 строк, в среднем ~70 символов
        for (int i = 0; i < 200000; ++i) {
            for (int j = 0; j < 10; ++j) {
                out << words[(i + j) % wordsCount] << ' ';
            }
            out << '\n';
        }
        file.close();
        return path;
        }));
}

void MainWindow::startTask()
{
    const QString path = m_pathEdit->text().trimmed();
    if (path.isEmpty()) {
        m_status->setText(QStringLiteral("Укажите путь к файлу"));
        return;
    }

    setBusy(true);
    m_progress->setValue(0);
    m_result->clear();
    m_status->setText(QStringLiteral("Парсинг..."));

    // Запуск задачи сигналом: уйдёт в рабочий поток через очередь.
    emit startParsing(path);
}

void MainWindow::cancelTask()
{
    if (m_parser)
        m_parser->cancel(); // потокобезопасно
    m_status->setText(QStringLiteral("Запрошена отмена..."));
}

void MainWindow::showSnapshot()
{
    if (!m_parser)
        return;
    const auto top = m_parser->topWords(10);
    showTop(top, QStringLiteral("Снимок ТОП-10 (во время парсинга)"));
}

void MainWindow::onProgress(int percent)
{
    m_progress->setValue(percent);
}

void MainWindow::onFinished(int totalWords, int uniqueWords, qint64 elapsedMs)
{
    setBusy(false);
    m_progress->setValue(100);
    m_status->setText(QStringLiteral("Готово: слов %1, уникальных %2, время %3 мс")
        .arg(totalWords).arg(uniqueWords).arg(elapsedMs));
    log(QStringLiteral("[GUI] finished: words=%1 unique=%2 ms=%3")
        .arg(totalWords).arg(uniqueWords).arg(elapsedMs));

    if (m_parser) {
        const auto top = m_parser->topWords(10);
        showTop(top, QStringLiteral("ТОП-10 слов"));
    }
}

void MainWindow::onError(const QString& message)
{
    setBusy(false);
    m_status->setText(QStringLiteral("Ошибка: %1").arg(message));
    log(QStringLiteral("[ERROR] %1").arg(message));
    QMessageBox::warning(this, QStringLiteral("Ошибка"), message);
}

void MainWindow::onCancelled()
{
    setBusy(false);
    m_status->setText(QStringLiteral("Отменено пользователем"));
    log(QStringLiteral("[GUI] cancelled"));
}

void MainWindow::showTop(const QList<QPair<QString, int>>& top, const QString& title)
{
    m_result->clear();
    m_result->appendPlainText(title);
    m_result->appendPlainText(QString(60, QLatin1Char('-')));
    for (int i = 0; i < top.size(); ++i) {
        m_result->appendPlainText(QStringLiteral("%1. %2 — %3")
            .arg(i + 1)
            .arg(top[i].first)
            .arg(top[i].second));
    }
}