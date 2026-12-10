#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QList>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QWidget>

class QThread;
class FileParser;
class QLineEdit;
class QPushButton;
class QProgressBar;
class QLabel;
class QPlainTextEdit;
class QVBoxLayout;
class QHBoxLayout;

class MainWindow : public QWidget
{
    Q_OBJECT // слоты GUI + собственный сигнал запуска задачи

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override; // корректный shutdown

signals:
    // Запуск задачи сигналом: уйдёт в рабочий поток через очередь.
    void startParsing(const QString& path);

private slots:
    void browseFile();
    void generateSample(); // QtConcurrent::run - третий подход
    void startTask();
    void cancelTask();
    void showSnapshot(); // topWords() во время парсинга (QMutex)

    void onProgress(int percent);
    void onFinished(int totalWords, int uniqueWords, qint64 elapsedMs);
    void onError(const QString& message);
    void onCancelled();

private:
    void setupUi();
    void setupThread();
    void shutdownThread();

    void setBusy(bool busy);
    void log(const QString& line);
    void showTop(const QList<QPair<QString, int>>& top, const QString& title);

    QThread* m_thread = nullptr;
    QPointer<FileParser> m_parser; // QPointer: worker удалится по finished

    QLineEdit* m_pathEdit = nullptr;
    QLineEdit* m_probeEdit = nullptr; // проверка отзывчивости GUI
    QPushButton* m_browseBtn = nullptr;
    QPushButton* m_genBtn = nullptr;
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_snapshotBtn = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_status = nullptr;
    QPlainTextEdit* m_result = nullptr;
    QPlainTextEdit* m_log = nullptr;

    QVBoxLayout* m_rootLayout = nullptr;
    QHBoxLayout* m_pathRow = nullptr;
    QHBoxLayout* m_btnRow = nullptr;

    bool m_running = false;
};

#endif 