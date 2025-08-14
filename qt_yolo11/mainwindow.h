#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>     // Qt主窗口基类
#include <QString>         // Qt字符串类
#include <QStringList>     // Qt字符串列表类
#include <QLineEdit>        // 文本输入框
#include <QPushButton>      // 按钮
#include <QLabel>          // 标签
#include <QTextEdit>       // 多行文本编辑器
#include <QRadioButton>    // 单选按钮
#include <QProcess>        // 外部进程管理
#include <QTimer>          // 定时器
#include <QFile>           // 文件操作
#include <memory>          // 智能指针

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    // 开始检测按钮点击处理槽
    void on_startBtn_clicked();

    // 停止检测按钮点击处理槽
    void on_stopBtn_clicked();

    // 记录检测结果到CSV文件的定时器槽
    void recordDetectionResult();

private:
    // 停止所有运行中的进程
    void stopAllProcesses();

    // 生成SSH命令参数
    QStringList getSSHCommandArgs(const QString &cmd);

    // 启动视频播放
    void startVideoPlayback();

    // ==================== UI组件 ====================

    // 输入框组件
    QLineEdit *ipEdit;           // IP地址输入框
    QLineEdit *userEdit;         // 用户名输入框
    QLineEdit *pwdEdit;          // 密码输入框
    QLineEdit *programPathEdit;  // 程序路径输入框
    QLineEdit *keyPathEdit;      // 密钥文件路径输入框

    // 按钮组件
    QPushButton *startBtn;       // 开始检测按钮
    QPushButton *stopBtn;        // 停止检测按钮

    // 显示组件
    QLabel *statusLabel;         // 状态显示标签
    QTextEdit *logEdit;         // 日志显示文本框

    // 选择组件
    QRadioButton *authTypeBox;   // 密钥认证选择框
    QRadioButton *pwdAuthBox;    // 密码认证选择框

    // ==================== 进程管理 ====================

    QProcess *sshProcess;        // SSH连接进程
    QProcess *videoProcess;      // 视频播放进程
    QTimer *recordTimer;         // 检测结果记录定时器

    // ==================== 状态变量 ====================

    int detectPid;               // 检测进程的PID
    qint64 lastLogPos;          // 上次日志解析位置
    bool useKeyAuth;            // 是否使用密钥认证标志
    QString keyPath;            // SSH密钥文件路径
    QString rtspUrl;            // RTSP视频流地址
    std::unique_ptr<QFile> resultFile;  // CSV结果文件智能指针
};

#endif // MAINWINDOW_H

