#include "mainwindow.h"
#include <QMessageBox>         // Qt消息框类
#include <QRegularExpression>  // Qt正则表达式类
#include <QTextStream>         // Qt文本流类
#include <QDir>                // Qt目录操作类
#include <QDateTime>           // Qt日期时间类
#include <QFileInfo>           // Qt文件信息类
#include <QTimer>              // Qt定时器类
#include <QVBoxLayout>         // Qt垂直布局管理器
#include <QHBoxLayout>         // Qt水平布局管理器
#include <QFormLayout>         // Qt表单布局管理器
#include <QGroupBox>           // Qt分组框
#include <QLineEdit>           // Qt单行文本输入框
#include <QPushButton>         // Qt按钮控件
#include <QLabel>              // Qt标签控件
#include <QTextEdit>           // Qt多行文本编辑器
#include <QRadioButton>        // Qt单选按钮
#include <QProcess>            // Qt进程管理类
#include <QFile>               // Qt文件操作类
#include <memory>              // C++智能指针

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
      , detectPid(-1)
      , lastLogPos(0)
      , useKeyAuth(true)
      , keyPath("~/.ssh/id_rsa")
      , resultFile(nullptr)
{
    // ==================== 窗口基础设置 ====================
    setWindowTitle("目标检测控制平台");
    resize(800, 600);

    // ==================== 创建中心部件和主布局 ====================
    QWidget *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);
    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget);

    // ==================== 配置区域 ====================
    QGroupBox *configGroup = new QGroupBox("开发板配置", centralWidget);
    QFormLayout *configLayout = new QFormLayout(configGroup);

    // ==================== 网络，密码，程序路径默认配置 ====================
    ipEdit = new QLineEdit("192.168.3.217", configGroup);
    userEdit = new QLineEdit("root", configGroup);
    pwdEdit = new QLineEdit(configGroup);
    pwdEdit->setEchoMode(QLineEdit::Password);
    programPathEdit = new QLineEdit("/demo/bin/atk_yolo11_object_recognize", configGroup);

    // ==================== 认证方式 ====================
    authTypeBox = new QRadioButton("密钥认证", configGroup);
    pwdAuthBox = new QRadioButton("密码认证", configGroup);
    authTypeBox->setChecked(useKeyAuth);
    pwdAuthBox->setChecked(!useKeyAuth);

    // ==================== 认证方式切换 ====================
    connect(authTypeBox, &QRadioButton::toggled, [this](bool checked) {
        useKeyAuth = checked;
        keyPathEdit->setEnabled(checked);
        pwdEdit->setEnabled(!checked);
    });

    keyPathEdit = new QLineEdit(keyPath, configGroup);

    // ==================== 表单布局排列 ====================
    configLayout->addRow("IP地址:", ipEdit);
    configLayout->addRow("用户名:", userEdit);
    configLayout->addRow(authTypeBox);
    configLayout->addRow("私钥路径:", keyPathEdit);
    configLayout->addRow(pwdAuthBox);
    configLayout->addRow("密码:", pwdEdit);
    configLayout->addRow("程序路径:", programPathEdit);
    mainLayout->addWidget(configGroup);

    // ==================== 控制按钮区域 ====================
    QHBoxLayout *buttonLayout = new QHBoxLayout();
    startBtn = new QPushButton("启动检测", centralWidget);
    stopBtn = new QPushButton("停止检测", centralWidget);
    stopBtn->setEnabled(false);
    statusLabel = new QLabel("状态: 未运行", centralWidget);

    buttonLayout->addWidget(startBtn);
    buttonLayout->addWidget(stopBtn);
    buttonLayout->addStretch();
    buttonLayout->addWidget(statusLabel);
    mainLayout->addLayout(buttonLayout);

    // ==================== 日志显示区域 ====================
    logEdit = new QTextEdit(centralWidget);
    logEdit->setReadOnly(true);
    mainLayout->addWidget(logEdit);

    // ==================== 初始化SSH进程 ====================
    sshProcess = new QProcess(this);

    // ==================== SSH连接 ====================
    connect(sshProcess, &QProcess::readyReadStandardOutput, [this]() {
        QString output = sshProcess->readAllStandardOutput().trimmed();
        logEdit->append("[开发板] " + output);

        // 解析检测进程ID
        QRegularExpression pidRegex("DETECT_PID=(\\d+)");
        QRegularExpressionMatch match = pidRegex.match(output);
        if (match.hasMatch()) {
            detectPid = match.captured(1).toInt();
            logEdit->append("获取PID: " + QString::number(detectPid));

            // 检测程序启动后，更新状态并准备启动视频
            statusLabel->setText("状态: 检测程序已启动");

            if (videoProcess->state() != QProcess::Running) {
                logEdit->append("检测程序就绪,1秒后启动视频播放...");
                QTimer::singleShot(1000, [this]() {
                    startVideoPlayback();
                });
            }
            return; // PID获取成功后直接返回，优先级最高
        }

        // 监听RTSP服务启动信号
        if ((output.contains("rtsp://") ||
             output.toLower().contains("streaming") ||
             output.toLower().contains("camera") ||
             output.contains("live/main_stream")) &&
            videoProcess->state() != QProcess::Running) {

            logEdit->append("检测到RTSP服务启动信号");
            statusLabel->setText("状态: RTSP服务已启动");
            logEdit->append("立即启动视频播放...");
            startVideoPlayback();
            return;
        }

        // 监听第一个检测结果
        if (output.contains("[DETECTION]") && videoProcess->state() != QProcess::Running) {
            logEdit->append("检测到第一个检测结果，立即启动视频...");
            statusLabel->setText("状态: 检测运行中");
            startVideoPlayback();
            return;
        }

        // 其他输出，更新状态为运行中
        if (videoProcess->state() != QProcess::Running) {
            statusLabel->setText("状态: 等待服务启动...");
        }
    });

    // ==================== SSH连接错误 ====================
    connect(sshProcess, &QProcess::readyReadStandardError, [this]() {
        QString error = sshProcess->readAllStandardError().trimmed();
        logEdit->append("[SSH错误] " + error);
    });

    // ==================== SSH进程错误 ====================
    connect(sshProcess, &QProcess::errorOccurred, [this](QProcess::ProcessError error) {
        logEdit->append("[致命错误] SSH进程错误: " + sshProcess->errorString());
        stopAllProcesses();
        startBtn->setEnabled(true);
        stopBtn->setEnabled(false);
        statusLabel->setText("状态: 错误");
    });

    // ==================== SSH进程退出 ====================
    connect(sshProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            [this](int exitCode, QProcess::ExitStatus status) {
                QString exitStatusStr = (status == QProcess::NormalExit) ? "正常" : "崩溃";
                logEdit->append(QString("SSH进程已退出 (状态: %1, 代码: %2)")
                                    .arg(exitStatusStr).arg(exitCode));

                if (status != QProcess::NormalExit || exitCode != 0) {
                    logEdit->append("开发板程序异常退出");
                    stopAllProcesses();
                    startBtn->setEnabled(true);
                    stopBtn->setEnabled(false);
                    statusLabel->setText("状态: 异常停止");
                }
            });

    videoProcess = new QProcess(this);

    // ==================== 视频播放输出 ====================
    connect(videoProcess, &QProcess::readyReadStandardOutput, [this]() {
        logEdit->append("[视频输出] " + videoProcess->readAllStandardOutput().trimmed());
    });

    // ==================== 视频播放错误 ====================
    connect(videoProcess, &QProcess::readyReadStandardError, [this]() {
        logEdit->append("[视频错误] " + videoProcess->readAllStandardError().trimmed());
    });

    // ==================== 初始化定时器 ====================
    recordTimer = new QTimer(this);
    connect(recordTimer, &QTimer::timeout, this, &MainWindow::recordDetectionResult);

    // ==================== 连接按钮信号槽 ====================
    connect(startBtn, &QPushButton::clicked, this, &MainWindow::on_startBtn_clicked);
    connect(stopBtn, &QPushButton::clicked, this, &MainWindow::on_stopBtn_clicked);

    resultFile.reset();
}

/**
 * @brief MainWindow析构函数
 * 确保所有进程正确停止，资源正确释放
 */
MainWindow::~MainWindow() {
    stopAllProcesses();
    // resultFile 智能指针会自动释放，无需手动delete
}

/**
 * @brief 生成SSH命令参数
 * @param cmd 要在远程执行的命令
 * @return 完整的SSH命令参数列表
 *
 * 功能：根据当前的认证设置和用户输入，生成完整的SSH连接参数
 */
QStringList MainWindow::getSSHCommandArgs(const QString &cmd) {
    QStringList args;

    // 添加SSH通用选项
    args << "-o" << "StrictHostKeyChecking=no"; // 跳过主机密钥检查

    // 根据认证方式添加相应参数
    if (useKeyAuth) {
        QString key = keyPathEdit->text();

        // 处理波浪号路径（~表示用户主目录）
        if (key.startsWith("~")) {
            key = QDir::homePath() + key.mid(1);
        }

        // 检查私钥文件是否存在
        if (QFile::exists(key)) {
            args << "-i" << key;                // 添加私钥参数
        } else {
            logEdit->append("[警告] 私钥不存在，切换到密码认证");
            useKeyAuth = false;                 // 自动切换到密码认证
        }
    }

    // 添加用户@主机和要执行的命令
    args << QString("%1@%2").arg(userEdit->text()).arg(ipEdit->text()) << cmd;
    return args;
}

/**
 * @brief 启动检测按钮点击处理
 *
 * 完整的启动流程：
 * 1. 输入验证
 * 2. 停止之前的进程
 * 3. 建立SSH连接
 * 4. 启动开发板检测程序
 * 5. 初始化RTSP检查
 * 6. 创建结果文件
 * 7. 启动定时器
 */
void MainWindow::on_startBtn_clicked() {
    // ==================== 输入验证 ====================
    if (ipEdit->text().isEmpty() || userEdit->text().isEmpty() || programPathEdit->text().isEmpty()) {
        QMessageBox::warning(this, "输入错误", "请填写IP地址、用户名和程序路径");
        return;
    }

    // ==================== 进程状态检查 ====================
    if (sshProcess->state() == QProcess::Running || videoProcess->state() == QProcess::Running || detectPid > 0) {
        logEdit->append("停止之前的进程...");
        stopAllProcesses();
        QTimer::singleShot(1000, this, &MainWindow::on_startBtn_clicked);
        return;
    }

    // ==================== 拼接模型和标签路径 ====================
    QString programPath = programPathEdit->text();
    QString programDir = QFileInfo(programPath).absolutePath();
    QString modelPath = programDir + "/yolo11n-precompile.rknn";
    QString labelPath = programDir + "/coco_80_labels_list.txt";

    // ==================== 准备SSH连接 ====================
    // 检测脚本参数：可执行文件、模型、标签
    QString detectCmd = QString("/root/start_detection.sh %1 %2 %3")
        .arg(programPath)
        .arg(modelPath)
        .arg(labelPath);
    QStringList args = getSSHCommandArgs(detectCmd);
    args.insert(0, "-t");

    // ==================== 启动SSH进程 ====================
    logEdit->clear();
    logEdit->append("启动开发板程序: ssh " + args.join(" "));

    sshProcess->start("ssh", args);

    if (!sshProcess->waitForStarted(5000)) {
        QMessageBox::critical(this, "启动失败", "无法启动SSH连接,请检查网络和认证设置");
        startBtn->setEnabled(true);
        stopBtn->setEnabled(false);
        statusLabel->setText("状态: 启动失败");
        detectPid = -1;  // 重置PID状态
        return;
    }

    logEdit->append("SSH连接已建立,等待开发板响应...");

    // ==================== 设置视频流URL ====================
    rtspUrl = QString("rtsp://%1/live/main_stream").arg(ipEdit->text());
    logEdit->append("视频流地址: " + rtspUrl);

    // ==================== 创建检测结果文件 ====================
    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss");
    QString fileName = QString("detection_%1.csv").arg(timestamp);
    QString filePath = QDir::currentPath() + "/" + fileName;

    resultFile.reset(new QFile(filePath));

    if (resultFile->open(QIODevice::WriteOnly | QIODevice::Text)) {
        // 写入UTF-8 BOM
        resultFile->write(QByteArray::fromHex("EFBBBF"));

        QTextStream stream(resultFile.get());
        stream.setCodec("UTF-8");
        stream.setGenerateByteOrderMark(false);

        // CSV文件的列结构
        stream << QString::fromUtf8("时间,类别,坐标1,坐标2,坐标3,坐标4,置信度\n");
        stream.flush();

        logEdit->append("结果文件: " + filePath + " (UTF-8, 四点坐标格式)");
    } else {
        logEdit->append("[警告] 无法创建结果文件: " + resultFile->errorString());
        resultFile.reset();
    }

    // ==================== 启动定时器和更新界面状态 ====================
    recordTimer->start(1000);
    startBtn->setEnabled(false);
    stopBtn->setEnabled(true);
    statusLabel->setText("状态: 启动中...");
}

/**
 * @brief 停止检测按钮点击处理
 * 停止所有进程并恢复界面状态
 */
void MainWindow::on_stopBtn_clicked() {
    stopAllProcesses();
    startBtn->setEnabled(true);
    stopBtn->setEnabled(false);
    statusLabel->setText("状态: 已停止");
}

/**
 * @brief 停止所有运行中的进程
 *
 * 停止顺序：
 * 1. 停止所有定时器
 * 2. 断开RTSP连接
 * 3. 停止视频播放进程
 * 4. 停止SSH连接进程
 * 5. 关闭结果文件
 */
void MainWindow::stopAllProcesses() {
    logEdit->append("开始停止所有进程...");

    // ==================== 停止定时器 ====================
    recordTimer->stop();

    // ==================== 停止视频进程 ====================
    if (videoProcess->state() == QProcess::Running) {
        logEdit->append("停止视频播放进程...");
        videoProcess->terminate();
        if (!videoProcess->waitForFinished(3000)) {
            logEdit->append("强制终止视频进程");
            videoProcess->kill();
            videoProcess->waitForFinished(1000);
        }
    }

    // ==================== 停止开发板检测进程 ====================
    if (detectPid > 0) {
        logEdit->append(QString("优雅地远程终止检测进程: kill %1 (SIGTERM)").arg(detectPid));
        QProcess *killProcess = new QProcess(this);
        QString killCmd = QString("kill %1").arg(detectPid);
        QStringList killArgs;
        killArgs << "-o" << "StrictHostKeyChecking=no";
        if (useKeyAuth) {
            QString key = keyPathEdit->text();
            if (key.startsWith("~")) key = QDir::homePath() + key.mid(1);
            if (QFile::exists(key)) killArgs << "-i" << key;
        }
        killArgs << QString("%1@%2").arg(userEdit->text()).arg(ipEdit->text()) << killCmd;
        killProcess->start("ssh", killArgs);
        if (killProcess->waitForFinished(3000)) {
            logEdit->append("检测进程已发送SIGTERM信号");
        } else {
            logEdit->append("[警告] SIGTERM信号发送超时");
        }
        killProcess->deleteLater();
        detectPid = -1;
    } else {
        // 如果没有PID，尝试用程序名终止
        QString exeName = QFileInfo(programPathEdit->text()).fileName();
        if (!exeName.isEmpty()) {
            logEdit->append(QString("尝试远程终止进程: pkill %1").arg(exeName));
            QProcess *pkillProcess = new QProcess(this);
            QString pkillCmd = QString("pkill %1").arg(exeName);
            QStringList pkillArgs;
            pkillArgs << "-o" << "StrictHostKeyChecking=no";
            if (useKeyAuth) {
                QString key = keyPathEdit->text();
                if (key.startsWith("~")) key = QDir::homePath() + key.mid(1);
                if (QFile::exists(key)) pkillArgs << "-i" << key;
            }
            pkillArgs << QString("%1@%2").arg(userEdit->text()).arg(ipEdit->text()) << pkillCmd;
            pkillProcess->start("ssh", pkillArgs);
            if (pkillProcess->waitForFinished(3000)) {
                logEdit->append("检测进程已尝试终止（进程名）");
            } else {
                logEdit->append("[警告] pkill命令执行超时");
            }
            pkillProcess->deleteLater();
        } else {
            logEdit->append("未获取到检测进程PID且程序路径为空，无法自动终止进程");
        }
    }

    // ==================== 停止SSH进程 ====================
    if (sshProcess->state() == QProcess::Running) {
        logEdit->append("停止SSH连接...");
        sshProcess->terminate();
        if (!sshProcess->waitForFinished(3000)) {
            logEdit->append("强制终止SSH进程");
            sshProcess->kill();
            sshProcess->waitForFinished(1000);
        }
    }

    // ==================== 关闭结果文件 ====================
    if (resultFile && resultFile->isOpen()) {
        resultFile->close();
        logEdit->append("结果文件已保存");
    }

    logEdit->append("所有进程已停止");
}

/**
 * @brief 记录检测结果到CSV文件
 *
 * 功能：
 * 1. 增量解析日志内容
 * 2. 使用正则表达式提取检测结果
 * 3. 将结果写入CSV文件
 *
 * 新的检测结果格式：
 * [DETECTION] Found 4 objects:
 *   - keyboard: 91.28% at (428,814,718,1076)
 *   - person: 77.23% at (78,1150,718,1278)
 *
 * 坐标格式待确认：可能是 x,y,width,height 或 x1,y1,x2,y2
 */
void MainWindow::recordDetectionResult() {
    if (!resultFile || !resultFile->isOpen()) return;

    // ==================== 获取新增日志内容 ====================
    QString log = logEdit->toPlainText();
    QString newLog = log.mid(lastLogPos);
    lastLogPos = log.size();

    if (newLog.isEmpty()) return;

    // ==================== 正则表达式模式 ====================
    // 匹配格式：  - keyboard: 91.28% at (428,814,718,1076)
    QRegularExpression detectionRegex(
        "\\s*-\\s*([^:]+):\\s*(\\d*\\.\\d+)%\\s+at\\s+\\(\\s*(-?\\d+),(-?\\d+),(-?\\d+),(-?\\d+)\\s*\\)"
            );

    // ==================== 解析检测结果 ====================
    QRegularExpressionMatchIterator i = detectionRegex.globalMatch(newLog);

    while (i.hasNext()) {
        QRegularExpressionMatch match = i.next();

        // 提取所有信息
        QString className = match.captured(1).trimmed();    // 类别名称
        QString confidence = match.captured(2);             // 置信度
        QString coord1 = match.captured(3);                 // 坐标1
        QString coord2 = match.captured(4);                 // 坐标2
        QString coord3 = match.captured(5);                 // 坐标3
        QString coord4 = match.captured(6);                 // 坐标4

        // ==================== 写入CSV文件 ====================
        QTextStream stream(resultFile.get());
        stream.setCodec("UTF-8");

        QString currentTime = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss");

        QString csvLine = QString::fromUtf8("%1,%2,%3,%4,%5,%6,%7\n")
                              .arg(currentTime)    // 时间
                              .arg(className)      // 类别
                              .arg(coord1)         // 坐标1
                              .arg(coord2)         // 坐标2
                              .arg(coord3)         // 坐标3
                              .arg(coord4)         // 坐标4
                              .arg(confidence);    // 置信度

        stream << csvLine;
        stream.flush();

        // 日志显示，方便观察实际数值判断格式
        logEdit->append(QString("[记录] %1 (%2%): (%3,%4,%5,%6)")
                            .arg(className)      // %1
                            .arg(confidence)     // %2
                            .arg(coord1)         // %3
                            .arg(coord2)         // %4
                            .arg(coord3)         // %5
                            .arg(coord4));       // %6
    }
}

/**
 * @brief 启动视频播放
 *
 * 使用ffplay在独立窗口中播放RTSP视频流
 * 采用TCP模式和优化参数以减少延迟和提高启动速度
 */
void MainWindow::startVideoPlayback() {
    logEdit->append("[视频播放] 启动视频播放...");

    if (videoProcess->state() == QProcess::Running) {
        videoProcess->terminate();
        videoProcess->waitForFinished(1000);
    }

    // ==================== 构建ffplay命令 ====================
    QString ffplayCmd = QString("ffplay -hide_banner -loglevel error "
                                "-rtsp_transport tcp "                    // 网络传输：使用TCP协议
                                "-fflags nobuffer+fastseek+flush_packets " // 缓冲控制：禁用缓冲+快速定位+立即刷新数据包
                                "-flags low_delay "                       // 延迟优化：启用低延迟模式
                                "-probesize 32 "                         // 格式探测：限制探测大小为32字节
                                "-analyzeduration 1 "                    // 分析时长：限制为1秒
                                "-sync ext "                             // 同步方式：使用外部时钟同步
                                "-framedrop "                            // 丢帧策略：允许丢帧以保持实时性
                                "-avioflags direct "                     // I/O模式：启用直接I/O
                                "-window_title 'YOLO视频流' "          // 窗口标题：设置播放窗口的中文标题
                                "%1").arg(rtspUrl);                      // URL占位符：安全地插入RTSP地址

    logEdit->append("[视频播放] 启动命令: " + ffplayCmd);

    videoProcess->start("/bin/sh", QStringList() << "-c" << ffplayCmd);

    if (videoProcess->waitForStarted(1500)) {
        logEdit->append("[视频播放] ✓ 视频播放已启动");
        statusLabel->setText("状态: 运行中 (视频播放)");
    } else {
        logEdit->append("[视频播放] ✗ 视频播放启动失败: " + videoProcess->errorString());
        statusLabel->setText("状态: 运行中 (播放失败)");
    }
}
