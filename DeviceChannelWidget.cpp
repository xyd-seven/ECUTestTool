#include "DeviceChannelWidget.h"
#include "SnManager.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>
#include <QDateTime>
#include <QSettings>

DeviceChannelWidget::DeviceChannelWidget(int id, QWidget *parent)
    : QWidget(parent), m_id(id)
{
    m_serial = new QSerialPort(this);

    // =============================================================
    // 【修复 1】 必须在这里 new 出对象，否则后面用的时候程序直接崩
    // =============================================================
    m_snManager = new SnManager(this);
    // 加载白名单 (确保 configs 目录下有 whitelist.csv，否则校验会失败)
    m_snManager->loadData("configs/sn_data.csv");

    setupUi();

    m_testTimer = new QTimer(this);
    m_testTimer->setSingleShot(true);
    connect(m_testTimer, &QTimer::timeout, this, &DeviceChannelWidget::onTestTimeout);

    // 连接串口信号
    connect(m_serial, &QSerialPort::readyRead, this, &DeviceChannelWidget::onSerialReadyRead);

    // =============================================================
    // 【优化】 移除 ConfigManager::instance().loadConfig(...)
    // ConfigManager 是单例，MainWindow 启动时已经加载过了，这里不要重复加载
    // =============================================================
}

// ====================================================================
// 1. 界面构建
// ====================================================================
void DeviceChannelWidget::setupUi() {
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(2, 2, 2, 2);
    mainLayout->setSpacing(2);

    m_group = new QGroupBox(QString("通道 %1").arg(m_id));
    setChannelStatus(true);

    QVBoxLayout *groupLayout = new QVBoxLayout(m_group);
    groupLayout->setContentsMargins(4, 6, 4, 4);
    groupLayout->setSpacing(4);

    // --- A. 顶部控制栏 ---
    QHBoxLayout *topLayout = new QHBoxLayout();

    m_cbModel = new QComboBox();
    QStringList configFiles = ConfigManager::getConfigFileList();
    if (configFiles.isEmpty()) {
        m_cbModel->addItem("默认配置");
        m_cbModel->setEnabled(false);
    } else {
        m_cbModel->addItems(configFiles);
        m_cbModel->setCurrentIndex(0);
        ConfigManager::instance().loadConfig(m_cbModel->currentText());
    }
    m_cbModel->setMaximumWidth(100);

    m_cbPort = new QComboBox();
    const auto ports = QSerialPortInfo::availablePorts();
    for(const auto &info : ports) m_cbPort->addItem(info.portName());
    m_cbPort->setMaximumWidth(80);

    // -----------------------------------------------------------------
    // [新增] 自动记忆功能开始
    // -----------------------------------------------------------------

    // 1. 定义配置文件的 Key (例如: Port_Ch1, Port_Ch2)
    QString configKey = QString("Port_Ch%1").arg(m_id);

    // 2. 读取上次保存的配置
    QSettings settings("AppConfig.ini", QSettings::IniFormat);
    QString savedPort = settings.value(configKey).toString();

    // 3. 尝试恢复选项
    if (!savedPort.isEmpty()) {
        int idx = m_cbPort->findText(savedPort);
        if (idx != -1) {
            // 如果上次存的端口现在还存在，就选中它
            m_cbPort->setCurrentIndex(idx);
        } else {
            // (可选) 如果上次的端口没插上，您可以选择什么都不做，或者把它加进去提示用户
            // m_cbPort->addItem(savedPort + "(离线)");
        }
    } else {
        // 如果是第一次运行，默认尝试选中 COM + 通道号 (例如通道1选COM1)
        int defaultIdx = m_cbPort->findText(QString("COM%1").arg(m_id));
        if (defaultIdx != -1) {
            m_cbPort->setCurrentIndex(defaultIdx);
        }
    }

    // 4. 连接信号：用户手动切换时，立即保存到文件
    // 注意：这里使用了 lambda 表达式捕获 configKey
    connect(m_cbPort, &QComboBox::currentTextChanged, this, [=](const QString &text){
        QSettings s("AppConfig.ini", QSettings::IniFormat);
        s.setValue(configKey, text); // 写入配置
    });

    // -----------------------------------------------------------------
    // [新增] 自动记忆功能结束
    // -----------------------------------------------------------------

    m_cbBaud = new QComboBox();
    m_cbBaud->addItems({"9600", "115200","460800", "921600"});
    m_cbBaud->setCurrentText("115200");
    m_cbBaud->setMaximumWidth(70);

    QPushButton *btnStart = new QPushButton("开启");
    QPushButton *btnStop = new QPushButton("停止");
    QPushButton *btnClear = new QPushButton("清空");
    btnStart->setStyleSheet("color: green; font-weight: bold;");
    btnStop->setStyleSheet("color: red;");
    btnStart->setMaximumWidth(50);
    btnStop->setMaximumWidth(50);
    btnClear->setMaximumWidth(50);

    topLayout->addWidget(new QLabel("机型:"));
    topLayout->addWidget(m_cbModel);
    topLayout->addWidget(new QLabel("端口:"));
    topLayout->addWidget(m_cbPort);
    topLayout->addWidget(new QLabel("波特:"));
    topLayout->addWidget(m_cbBaud);
    topLayout->addWidget(btnStart);
    topLayout->addWidget(btnStop);
    topLayout->addWidget(btnClear);
    topLayout->addStretch();

    // --- B. 身份比对区 (两行) ---
    QGridLayout *compareLayout = new QGridLayout();
    compareLayout->setContentsMargins(0, 0, 0, 0);
    compareLayout->setSpacing(4);

    QLabel *lblScan = new QLabel("扫码输入:");
    lblScan->setFont(QFont("Microsoft YaHei", 9, QFont::Bold));
    m_editBarcode = new QLineEdit();
    m_editBarcode->setPlaceholderText("请扫描设备二维码...");
    m_editBarcode->setFont(QFont("Arial", 10));

    QLabel *lblRead = new QLabel("串口读取:");
    lblRead->setFont(QFont("Microsoft YaHei", 9, QFont::Bold));
    m_editSerialRead = new QLineEdit();
    m_editSerialRead->setPlaceholderText("等待读取 IMEI/IMSI/MAC...");
    m_editSerialRead->setFont(QFont("Arial", 10));
    m_editSerialRead->setReadOnly(true);
    m_editSerialRead->setStyleSheet("background-color: #F0F0F0; color: #555;");

    compareLayout->addWidget(lblScan, 0, 0);
    compareLayout->addWidget(m_editBarcode, 0, 1);
    compareLayout->addWidget(lblRead, 1, 0);
    compareLayout->addWidget(m_editSerialRead, 1, 1);

    // --- C. 结果表格 (8列) ---
    m_tableRes = new QTableWidget();
    m_tableRes->setColumnCount(8);
    m_tableRes->setHorizontalHeaderLabels({"项", "值", "项", "值", "项", "值", "项", "值"});
    m_tableRes->verticalHeader()->setVisible(false);

    QHeaderView* header = m_tableRes->horizontalHeader();
    for(int k=0; k<4; k++) {
        header->setSectionResizeMode(k*2, QHeaderView::ResizeToContents);
        header->setSectionResizeMode(k*2+1, QHeaderView::Stretch);
    }
    m_tableRes->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_tableRes->verticalHeader()->setDefaultSectionSize(26);

    // --- D. 日志窗口 (大容量) ---
    m_logView = new QPlainTextEdit();
    m_logView->setReadOnly(true);
    m_logView->setMinimumHeight(60);
    m_logView->setMaximumHeight(150);
    m_logView->setFont(QFont("Consolas", 9));
    m_logView->setMaximumBlockCount(3000);

    // --- E. 组装 ---
    groupLayout->addLayout(topLayout);
    groupLayout->addLayout(compareLayout);
    groupLayout->addWidget(m_tableRes);
    groupLayout->addWidget(m_logView);
    mainLayout->addWidget(m_group);

    // --- F. 信号 ---
    connect(btnStart, &QPushButton::clicked, this, &DeviceChannelWidget::onStartClicked);
    connect(btnStop, &QPushButton::clicked, this, &DeviceChannelWidget::onStopClicked);
    connect(m_serial, &QSerialPort::readyRead, this, &DeviceChannelWidget::onSerialReadyRead);
    connect(m_editBarcode, &QLineEdit::textChanged, this, &DeviceChannelWidget::onBarcodeChanged);

    connect(m_cbModel, &QComboBox::currentTextChanged, this, [=](const QString &fileName){
        if (fileName.isEmpty() || fileName == "默认配置") return;
        m_logView->appendPlainText(QString(">>> Load: %1").arg(fileName));
        ConfigManager::instance().loadConfig(fileName);
        resetUI();
    });

    connect(btnClear, &QPushButton::clicked, this, [=](){
        m_buffer.clear();
        m_logView->clear();
        resetUI();
    });
}

// ====================================================================
// 2. 界面重置
// ====================================================================
void DeviceChannelWidget::resetUI(bool keepBarcode) {
    // 0. 停止上一轮计时
    if (m_testTimer->isActive()) {
        m_testTimer->stop();
    }

    // 1. 清空数据容器
    m_expectedIds.clear();
    m_currentIds.clear();
    m_buffer.clear();
    m_mapResRow.clear(); // [修复] 记得清空行索引缓存，否则表格重绘会乱

    // 2. 重置状态
    m_hasError = false;
    m_isImeiMismatch = false;
    m_isTesting = false;
    m_lastResetTime = QDateTime::currentMSecsSinceEpoch();

    // =========================================================
    // 3. 界面元素重置
    // =========================================================

    // 3.1 清空串口显示区 (这是必须的，因为是新测试)
    // 先手动清空显示部分，防止 updateSerialDisplay 还有旧缓存
    if(m_editSerialRead) {
        m_editSerialRead->clear();
        m_editSerialRead->setStyleSheet("background-color: #F0F0F0; color: #555;");
    }

    // =============================================================
    // 【逻辑修复】 根据传入参数决定是否清空条码
    // PLC 自动启动时：调用 resetUI(false) -> 清空旧条码 (随后 MainWindow 会填新条码)
    // 人工点击清空时：调用 resetUI(false) -> 清空一切
    // 如果未来有“保留条码重测”的需求：调用 resetUI(true)
    // =============================================================
    if (!keepBarcode && m_editBarcode) {
        m_editBarcode->clear();
        m_editBarcode->setStyleSheet("");
    }

    // =========================================================
    // 4. 重建表格 (逻辑保持不变)
    // =========================================================
    auto teleRules = ConfigManager::instance().getTelemetryRules();
    // 向上取整计算行数
    int rows = (teleRules.size() + 3) / 4;

    m_tableRes->clear();
    m_tableRes->setRowCount(rows);
    m_tableRes->setColumnCount(8);
    m_tableRes->setHorizontalHeaderLabels({"项", "值", "项", "值", "项", "值", "项", "值"});
    m_tableRes->verticalHeader()->setVisible(false);

    m_mapResRow.clear();
    m_expectedBarcode.clear();

    for(int i=0; i<teleRules.size(); i++) {
        int r = i / 4;
        int c_base = (i % 4) * 2;

        QTableWidgetItem *head = new QTableWidgetItem(teleRules[i].name);
        head->setBackground(QColor(240, 240, 240)); // 浅灰背景
        head->setFont(QFont("Microsoft YaHei", 9));
        head->setFlags(Qt::ItemIsEnabled); // 设为只读
        m_tableRes->setItem(r, c_base, head);

        QTableWidgetItem *resItem = new QTableWidgetItem("WAIT");
        resItem->setTextAlignment(Qt::AlignCenter);
        resItem->setFont(QFont("Arial", 9));
        resItem->setBackground(Qt::white);
        resItem->setForeground(Qt::black);
        m_tableRes->setItem(r, c_base + 1, resItem);

        m_mapResRow[teleRules[i].key] = i;
    }

    // 5. 日志清空
    if(m_logView) {
        m_logView->clear();
        m_logView->appendPlainText("--- 等待开始 ---");
    }

    // 恢复默认状态 (白色背景)，表示空闲/等待
    setChannelStatus(false);
}

// ====================================================================
// 3. 串口数据处理
// ====================================================================
void DeviceChannelWidget::onSerialReadyRead() {
    QByteArray data = m_serial->readAll();

    // ========================================================
    // [新增] 实时写入文件
    // ========================================================
    if (m_logFile && m_logFile->isOpen()) {
        m_logFile->write(data);
        m_logFile->flush(); // 立即刷新，防止程序崩溃数据丢失
    }
    // ========================================================

    if (!m_isTesting) {
        // 可选：把缓冲区读空丢弃，防止下次启动时读到旧数据
        m_serial->readAll();
        return;
    }

    m_buffer.append(data);

    // 防止缓存爆炸 (保留最近 20KB)
    if(m_buffer.size() > 20480) m_buffer.clear();

    processBuffer();
}

void DeviceChannelWidget::processBuffer() {
    while(true) {
        // 同时查找 \n 和 \r
        int idxN = m_buffer.indexOf('\n');
        int idxR = m_buffer.indexOf('\r');
        int idx = -1;

        // 找最早出现的换行符
        if (idxN != -1 && idxR != -1) idx = qMin(idxN, idxR);
        else if (idxN != -1) idx = idxN;
        else if (idxR != -1) idx = idxR;
        else break; // 没找到换行符，退出等待更多数据

        // 提取一行
        QString line = QString::fromLocal8Bit(m_buffer.left(idx)).trimmed();

        // 移除已处理的数据 (包括换行符自己)
        m_buffer.remove(0, idx + 1);

        if(!line.isEmpty()) {
            parseLine(line);
            // 只有非空行才记录日志，避免日志里全是空行
            m_logView->appendPlainText(line);
        }
    }
}

// ====================================================================
// [修正版 v7] 核心解析逻辑 (包含 IMSI 智能抗噪 + 全局自愈)
// ====================================================================
void DeviceChannelWidget::parseLine(const QString &line) {
    if(!m_isTesting) return;

    QString cleanLine = line.trimmed();
    if (cleanLine.isEmpty()) return;

    // A. 遥测数据处理 ($info)
    if(cleanLine.contains("$info,")) {
        int start = cleanLine.indexOf("$info,");
        parseTelemetry(cleanLine.mid(start + 6));
        if (!m_hasError) performComparison();
        return;
    }

    // B. 身份数据处理 (IMEI / IMSI)
    const auto idRules = ConfigManager::instance().getIdentityRules();
    bool dataUpdated = false;

    for(const auto& rule : idRules) {
        if(!rule.enable) continue;

        if(cleanLine.startsWith(rule.prefix, Qt::CaseInsensitive)) {
            QString key = rule.key.toUpper();
            QString val = cleanLine.mid(rule.prefix.length()).trimmed();
            if (val.startsWith(":")) val = val.mid(1).trimmed();
            if(val.isEmpty()) continue;

            // 获取当前内存里已有的值
            QString currentStored = m_currentIds.value(key);

            // =======================================================
            // [智能抗噪逻辑 2.0]
            // =======================================================
            bool isNoise = false;

            // case 1: 针对 "有固定期望值" 的字段 (如 IMEI)
            // 如果当前值已匹配期望，而新值不匹配 -> 视为噪声
            if (m_expectedIds.contains(key)) {
                QString expected = m_expectedIds.value(key);
                if (currentStored == expected && val != expected) {
                    isNoise = true;
                }
            }
            // case 2: 针对 "IMSI" (动态白名单验证)
            // 如果当前值已通过白名单，而新值无法通过白名单 -> 视为噪声 (修复你的问题)
            else if (key == "IMSI" && !currentStored.isEmpty()) {
                QString dummy;
                // 1. 检查"旧值"是否合法
                bool oldIsLegit = SnManager::instance()->checkIdentity(currentStored, dummy);

                if (oldIsLegit) {
                    // 2. 检查"新值"是否合法
                    bool newIsLegit = SnManager::instance()->checkIdentity(val, dummy);

                    // 如果旧的合法，新的非法 -> 肯定是干扰，丢弃！
                    if (!newIsLegit) {
                        isNoise = true;
                    }
                }
            }

            // 执行丢弃
            if (isNoise) {
                qDebug() << ">>> [抗噪] 忽略干扰数据:" << key << val << "(已锁定有效值:" << currentStored << ")";
                continue; // 跳过更新，直接处理下一行
            }

            // =======================================================
            // [去重与更新]
            // =======================================================
            qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (currentStored == val) {
                if (now - m_lastResetTime < 5000) continue;
            }

            m_currentIds.insert(key, val);
            updateSerialDisplay();
            dataUpdated = true;

            if (key == "IMEI") emit identityReported(val);
            break;
        }
    }

    // C. 全局健康检查 (数据更新后重新评估状态)
    if (dataUpdated) {

        bool isCleanNow = true;
        QString errorMsg;

        // 1. 检查 SN.txt 期望值 (IMEI 等)
        for(auto k : m_expectedIds.keys()) {
            QString curr = m_currentIds.value(k);
            QString exp = m_expectedIds.value(k);
            if (!curr.isEmpty() && curr != exp) {
                isCleanNow = false;
                errorMsg = QString("%1 不匹配 (期望:%2 实际:%3)").arg(k).arg(exp).arg(curr);
                if (k == "IMEI") m_isImeiMismatch = true;
                break;
            }
        }

        // 2. 检查 IMSI 白名单 & 自动补全 SN
        if (isCleanNow && m_currentIds.contains("IMSI")) {
            QString imsi = m_currentIds.value("IMSI");

            // 只要开启校验就查表
            if (ConfigManager::instance().isSnVerificationEnabled()) {
                QString outSn;
                bool isLegit = SnManager::instance()->checkIdentity(imsi, outSn);

                if (!isLegit) {
                    isCleanNow = false;
                    errorMsg = QString("非法 IMSI (不在白名单): %1").arg(imsi);
                    m_isImeiMismatch = true;
                } else {
                    // 合法 -> 更新 SN
                    m_currentIds.insert("SN", outSn);
                    updateSerialDisplay();

                    // 校验 SN 期望
                    if (m_expectedIds.contains("SN")) {
                        if (m_expectedIds.value("SN") != outSn) {
                            isCleanNow = false;
                            errorMsg = QString("SN 不匹配 (期望:%1 实际:%2)").arg(m_expectedIds.value("SN")).arg(outSn);
                        }
                    }
                }
            }
        }

        // 3. 检查 扫码枪输入 (Barcode) 一致性
        if (isCleanNow && !m_expectedBarcode.isEmpty()) {
            QString scanImei, scanSn;
            QRegExp rxImei("IMEI:(\\d+)");
            if (rxImei.indexIn(m_expectedBarcode) != -1) scanImei = rxImei.cap(1);

            QRegExp rxSn("S/N:(\\d+)");
            if (rxSn.indexIn(m_expectedBarcode) != -1) scanSn = rxSn.cap(1);

            QString currImei = m_currentIds.value("IMEI");
            if (!scanImei.isEmpty() && !currImei.isEmpty() && scanImei != currImei) {
                isCleanNow = false;
                errorMsg = QString("扫码 IMEI 不匹配 (扫码:%1 串口:%2)").arg(scanImei).arg(currImei);
                m_isImeiMismatch = true;
            }

            QString currSn = m_currentIds.value("SN");
            if (!scanSn.isEmpty() && !currSn.isEmpty() && scanSn != currSn) {
                isCleanNow = false;
                errorMsg = QString("扫码 SN 不匹配 (扫码:%1 库中:%2)").arg(scanSn).arg(currSn);
            }
        }

        // D. 应用状态
        if (isCleanNow) {
            if (m_hasError) {
                m_hasError = false;
                m_isImeiMismatch = false;
                if (m_logView) m_logView->appendPlainText(">>> Info: 数据已修正，错误状态清除。");
            }
            updateSerialDisplay(); // 去除红色
            performComparison();   // 尝试变绿
        } else {
            if (!m_hasError) {
                if (m_logView) m_logView->appendPlainText(">>> ERROR: " + errorMsg);
            }
            m_hasError = true;
            setChannelStatus(false); // 变红
            updateSerialDisplay();
        }
    }

    // [启动计时器]
    if (!m_testTimer->isActive()) {
        int timeoutMs = ConfigManager::instance().getTestTimeout();
        m_testTimer->start(timeoutMs);
        if (m_logView) m_logView->appendPlainText(QString(">>> 测试开始，倒计时: %1 秒").arg(timeoutMs/1000.0));
    }
}


// ====================================================================
// 5. 动态显示与比对 (已修复大小写问题)
// ====================================================================
void DeviceChannelWidget::updateSerialDisplay()
{
    QStringList displayParts;
    const auto idRules = ConfigManager::instance().getIdentityRules();

    // 1. 构造串口数据显示内容
    for(const auto& rule : idRules) {
        QString searchKey = rule.key.toUpper();
        if(m_currentIds.contains(searchKey)) {
            displayParts << QString("%1:%2").arg(searchKey, m_currentIds[searchKey]);
        }
    }
    QString fullInfo = displayParts.join(" ");
    m_editSerialRead->setText(fullInfo);

    // =========================================================
    // 【核心修复】 UI 颜色判定逻辑 (v10.1)
    // =========================================================

    // 默认状态：灰色 (等待数据)
    QString style = "background-color: #F0F0F0; color: #555; border: 1px solid #CCC;";

    // A. 如果已经出现了明确的错误 (如超时、混料) -> 红色
    if (m_hasError) {
        style = "background-color: #F2DEDE; color: #A94442; font-weight: bold; border: 2px solid red;";
    }
    // B. 如果有期望值 (即通过 CSV 映射了关系) -> 比较 期望值 vs 实际值
    else if (!m_expectedIds.isEmpty()) {
        bool allMatched = true;
        // 遍历所有期望的 ID (例如 IMEI)
        for(auto it = m_expectedIds.begin(); it != m_expectedIds.end(); ++it) {
            QString key = it.key();
            QString expVal = it.value(); // 这是从 CSV 查出来的 865...

            // 如果串口还没读到这个 Key，或者读到的值不等于期望值
            if (m_currentIds.value(key) != expVal) {
                allMatched = false;
                break;
            }
        }

        if (allMatched) {
            // 完全匹配 -> 绿色
            style = "background-color: #DFF0D8; color: #3C763D; font-weight: bold; border: 2px solid green;";
        }
    }
    // C. 如果没有期望值 (盲测模式) -> 只要有数据就暂定为绿色，除非有错误
    else if (!m_currentIds.isEmpty()) {
        style = "background-color: #DFF0D8; color: #3C763D; font-weight: bold; border: 2px solid green;";
    }

    m_editSerialRead->setStyleSheet(style);
}

void DeviceChannelWidget::onBarcodeChanged(const QString &text) {
    Q_UNUSED(text);
    updateSerialDisplay();
}

// ====================================================================
// 6. 辅助函数
// ====================================================================
void DeviceChannelWidget::onStartClicked() {
    // 1. 先关闭旧的（如果有）
    if(m_serial->isOpen()) m_serial->close();

    // 关闭旧日志文件
    if(m_logFile) {
        if(m_logFile->isOpen()) m_logFile->close();
        delete m_logFile;
        m_logFile = nullptr;
    }

    m_serial->setPortName(m_cbPort->currentText());
    m_serial->setBaudRate(m_cbBaud->currentText().toInt());

    if(m_serial->open(QIODevice::ReadWrite)) {
        m_logView->appendPlainText("--- 端口已打开 ---");

        // ========================================================
        // [新增] 创建日志文件逻辑
        // 路径格式: Logs/20260114/Ch1_123045.txt
        // ========================================================
        QString dirPath = QString("Logs/%1").arg(QDate::currentDate().toString("yyyyMMdd"));
        QDir dir;
        if(!dir.exists(dirPath)) dir.mkpath(dirPath); // 自动创建目录

        QString fileName = QString("%1/Ch%2_%3.txt")
                               .arg(dirPath)
                               .arg(m_id)
                               .arg(QDateTime::currentDateTime().toString("HHmmss"));

        m_logFile = new QFile(fileName);
        if(m_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            m_logView->appendPlainText(QString(">>> Log: %1").arg(fileName));
        } else {
            m_logView->appendPlainText(">>> Warning: 创建日志文件失败!");
        }
        // ========================================================
        resetUI();
        m_isTesting = true;
    } else {
        m_logView->appendPlainText("错误: 打开串口失败!");
    }
}

// 停止按钮
void DeviceChannelWidget::onStopClicked() {
    if(m_serial->isOpen()) {
        m_serial->close();
        m_isTesting = false;
        m_logView->appendPlainText("--- 端口已关闭 ---");

        // [新增] 关闭文件
        if(m_logFile) {
            if(m_logFile->isOpen()) m_logFile->close();
            delete m_logFile;
            m_logFile = nullptr;
        }

        setChannelStatus(true);
    }
}

// 析构函数
DeviceChannelWidget::~DeviceChannelWidget() {
    if (m_serial->isOpen()) m_serial->close();

    // [新增] 安全关闭文件
    if (m_logFile) {
        if (m_logFile->isOpen()) m_logFile->close();
        delete m_logFile;
    }
}

void DeviceChannelWidget::updateResultItem(const QString &key, const QString &val) {
    if(!m_mapResRow.contains(key)) return;
    int index = m_mapResRow[key];
    int row = index / 4;
    int col = (index % 4) * 2 + 1;

    QTableWidgetItem *item = m_tableRes->item(row, col);
    if(!item) return;

    auto rules = ConfigManager::instance().getTelemetryRules();
    if(index >= rules.size()) return;
    TestRule rule = rules[index];

    if (rule.type == Type_Display) {
        item->setText(val);
        item->setForeground(QBrush(QColor(0, 0, 200)));
        return;
    }
    if (item->text() == "OK") return;

    bool pass = false;
    double numVal = val.toDouble();
    if(rule.type == Type_Match) pass = (val == rule.targetVal);
    else if (rule.type == Type_NotMatch) pass = (val != rule.targetVal);
    else if (rule.type == Type_Range) pass = (numVal >= rule.minVal && numVal <= rule.maxVal);
    else pass = (val != "0" && !val.isEmpty());

    if(pass) {
        item->setText("OK");
        item->setBackground(QBrush(Qt::white));
        item->setForeground(QBrush(QColor(0, 150, 0)));
        item->setFont(QFont("Microsoft YaHei", 9, QFont::Bold));
    } else {
        item->setText(QString("NG (%1)").arg(val));
        item->setBackground(QBrush(QColor(255, 0, 0)));
        item->setForeground(QBrush(Qt::white));
        item->setFont(QFont("Arial", 8));
    }
}

// ===========================================================================
// [新增] 静态辅助函数：将生产数据写入 D 盘文件 (复刻 MFC 逻辑)
// ===========================================================================
static void saveToProductionLog(const QString &imei, const QString &sn, const QString &imsi) {
    // 只有数据齐全才保存，防止写入空行
    if (imei.isEmpty() || sn.isEmpty() || imsi.isEmpty()) return;

    QFile file("D:/ei_sn_si.txt");
    // 使用 Append 模式，追加到文件末尾；Text 模式会自动处理 Windows 换行符
    if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&file);
        // 格式: IMEI:869... S/N:182... IMSI:520...
        out << "IMEI:" << imei << " S/N:" << sn << " IMSI:" << imsi << "\n";
        file.close();
    }
}


// [修正版] 核心判定函数 performComparison
void DeviceChannelWidget::performComparison() {

    // --- 前置保护 ---
    if (!m_isTesting || m_hasError) return; // 已经错了就别再判了

    // =================================================================
    // [新增] 步骤 0: 强制校验扫码输入 vs 串口读取 (最高优先级)
    // =================================================================
    if (!m_expectedBarcode.isEmpty()) {

        // 1. 提取串口当前读到的实际值
        QString actualImei = m_currentIds.value("IMEI");
        QString actualImsi = m_currentIds.value("IMSI");

        // 只有当串口已经读到身份数据时，才进行比对
        if (!actualImei.isEmpty()) {

            // 2. 解析扫码期望值 (格式假设: IMEI:xxx S/N:yyy)
            QString expectedImei;
            QRegExp rxImei("IMEI:(\\d+)");
            if (rxImei.indexIn(m_expectedBarcode) != -1) {
                expectedImei = rxImei.cap(1);
            }

            // 3. [核心阻断] 比对 IMEI
            if (!expectedImei.isEmpty() && expectedImei != actualImei) {
                m_hasError = true;

                // 使用现有的布尔标志位
                m_isImeiMismatch = true;

                QString errMsg = QString(">>> [严重错误] IMEI 不匹配!\n期望: %1\n实际: %2")
                                     .arg(expectedImei).arg(actualImei);

                if (m_logView) m_logView->appendPlainText(errMsg);

                setChannelStatus(false); // 边框变红
                updateSerialDisplay();   // 【关键修复】 文字框也立即变红
                return; // 直接退出
            }
        }

        // 4. [核心阻断] 比对 IMSI与SN 的对应关系
        if (!actualImsi.isEmpty()) {
            QString expectedSn;
            QRegExp rxSn("S/N:(\\d+)");
            if (rxSn.indexIn(m_expectedBarcode) != -1) {
                expectedSn = rxSn.cap(1);
            }

            // 如果扫码里带了 SN，我们要验证这个 SN 和 IMSI 是否是一对
            if (!expectedSn.isEmpty()) {
                QString dbSn;
                // 去数据库查这个 IMSI 对应的 SN
                bool inWhitelist = SnManager::instance()->checkIdentity(actualImsi, dbSn);

                if (!inWhitelist) {
                    m_hasError = true;
                    if (m_logView) m_logView->appendPlainText(QString(">>> [错误] 串口 IMSI %1 不在白名单中!").arg(actualImsi));

                    setChannelStatus(false);
                    updateSerialDisplay(); // 【关键修复】 文字框变红
                    return;
                }

                if (dbSn != expectedSn) {
                    m_hasError = true;
                    QString errMsg = QString(">>> [严重错误] 混料报警!\nIMSI %1\n库中SN: %2\n扫码SN: %3")
                                         .arg(actualImsi).arg(dbSn).arg(expectedSn);
                    if (m_logView) m_logView->appendPlainText(errMsg);

                    setChannelStatus(false);
                    updateSerialDisplay(); // 【关键修复】 文字框变红
                    return;
                }
            }
        }
    }

    // =================================================================
    // 步骤 A: 检查 "身份期望值" (源自 D:/SN.txt 下发任务)
    // =================================================================
    bool identityPass = true;
    if (!m_expectedIds.isEmpty()) {
        for(auto key : m_expectedIds.keys()) {
            QString expected = m_expectedIds.value(key);
            QString current = m_currentIds.value(key);

            if (current.isEmpty()) {
                identityPass = false;
                break;
            }

            if (current != expected) {
                qDebug() << "   -> [身份] ❌ 不匹配:" << key << "期望:" << expected << "实际:" << current;
                identityPass = false;
                break;
            }
        }
    }

    // =================================================================
    // 步骤 B: 检查 "遥测规则"
    // =================================================================
    auto rules = ConfigManager::instance().getTelemetryRules();
    bool telemetryAllRecv = true;
    bool telemetryHasNG = false;

    for(int i = 0; i < rules.size(); ++i) {
        const auto& rule = rules[i];
        if(!rule.enable) continue;

        if(rule.type == Type_Display) continue; // Display 类型忽略

        int row = i / 4;
        int col = (i % 4) * 2 + 1;
        QTableWidgetItem *item = m_tableRes->item(row, col);

        // 检查是否有值
        if(!item || item->text() == "WAIT" || item->text().isEmpty()) {
            telemetryAllRecv = false;
            continue;
        }

        // 检查是否 NG
        if(item->text().startsWith("NG")) {
            telemetryHasNG = true;
        }
    }

    // =================================================================
    // 步骤 C: 最终综合判定
    // =================================================================
    if (!m_hasError && identityPass && telemetryAllRecv && !telemetryHasNG) {

        qDebug() << ">>> [结果] ✅ Channel" << m_id << "所有条件满足 -> 触发 PASS";

        // 写入 D 盘日志
        QString imei = m_currentIds.value("IMEI");
        QString sn   = m_currentIds.value("SN");
        QString imsi = m_currentIds.value("IMSI");
        saveToProductionLog(imei, sn, imsi);
        if (m_logView) m_logView->appendPlainText(">>> Data Saved: D:/ei_sn_si.txt");

        // 停止计时与锁定
        if (m_testTimer->isActive()) m_testTimer->stop();
        setChannelStatus(true);
        emit testFinished(m_id, true, Reason_None);

        m_logView->appendPlainText(">>> 最终结果: PASS (提前完成)");
        m_isTesting = false;
    }
}

void DeviceChannelWidget::setChannelStatus(bool active) {
    if(active) m_group->setStyleSheet("QGroupBox { border: 2px solid green; font-weight: bold; margin-top: 1ex; } QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top center; }");
    else m_group->setStyleSheet("QGroupBox { border: 2px solid red; font-weight: bold; margin-top: 1ex; } QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top center; }");
}

void DeviceChannelWidget::parseTelemetry(const QString &dataPart) {
    // 原始数据示例: "... v:4.211,t:0.776,35,pwr:1 ..."

    // 1. 先按逗号粗暴分割
    // 结果变成 list: ["v:4.211", "t:0.776", "35", "pwr:1"]
    const QStringList parts = dataPart.split(',', Qt::SkipEmptyParts);

    bool isNextT2 = false; // 标记位：下一个纯数字是否为 t2
    bool anyUpdate = false;

    for(const QString &part : parts) {
        QString cleanPart = part.trimmed();

        // --- 情况 A: 标准的 key:value (例如 t:0.776) ---
        if(cleanPart.contains(':')) {
            QStringList kv = cleanPart.split(':');
            if(kv.size() == 2) {
                QString key = kv[0].trimmed();
                QString val = kv[1].trimmed();

                // [特殊处理] 如果检测到 key 是 "t"
                if(key.compare("t", Qt::CaseInsensitive) == 0) {
                    // 1. 把前半部分(0.776) 映射给 "t1"
                    updateResultItem("t1", val);

                    // 2. 标记：下一个没有冒号的数字，就是 "t2"
                    isNextT2 = true;
                }
                else {
                    // 其他普通项 (v, pwr, mac...)
                    updateResultItem(key, val);
                    isNextT2 = false; // 重置标记
                }
                anyUpdate = true;
            }
        }
        // --- 情况 B: 没有冒号的纯数值 (例如 35) ---
        else if(!cleanPart.isEmpty()) {
            // 如果上一个项是 t，那这个项肯定是 t2
            if(isNextT2) {
                updateResultItem("t2", cleanPart);
                isNextT2 = false; // 用完即焚，防止误判
                anyUpdate = true;
            }
        }
    }

    if(anyUpdate) performComparison();
}

ScanResult DeviceChannelWidget::checkScanInput(const QString &code) {
    QString mySerialData = m_editSerialRead->text().trimmed();

    // 情况 A: 还没有串口数据，或者没开机
    if(mySerialData.isEmpty()) {
        // 如果光标在这个框里，用户非要扫，那就先把码填进去，显示灰色等待
        if(m_editBarcode->hasFocus()) {
            m_editBarcode->setText(code);
            return ScanResult::Mismatch; // 暂时算错，或者你可以定义一个 Wait 状态
        }
        return ScanResult::Ignore;
    }

    // 情况 B: 完美匹配 (Auto-Routing)
    // 逻辑：不管光标在不在我这，只要码对上了，我就认领
    if(code == mySerialData) { // 或者 contains
        m_editBarcode->setText(code);
        updateSerialDisplay(); // 触发变绿
        return ScanResult::Match;
    }

    // 情况 C: 不匹配，但是光标在我这里 (Focus Trap)
    // 逻辑：光标在我这，说明用户就是在测我，但是扫错了 -> 判 NG
    if(m_editBarcode->hasFocus()) {
        m_editBarcode->setText(code);
        updateSerialDisplay(); // 触发变红
        return ScanResult::Mismatch;
    }

    // 情况 D: 既不匹配，光标也不在我这 -> 跟我无关
    return ScanResult::Ignore;
}

// DeviceChannelWidget.cpp

void DeviceChannelWidget::onTestTimeout() {
    // 0. [安全检查] 如果已经不在测试状态，直接退出，防止多次触发
    if (!m_isTesting) return;

    // 1. [核心] 立即锁定状态位
    // 必须在做任何其他事情之前设为 false，这能配合 onSerialReadyRead 拦截后续数据
    m_isTesting = false;
    m_hasError = true;

    // 2. [核心] 物理关闭串口
    // 这是“停止打印”最有效的手段。不仅停止了接收，也释放了硬件资源。
    if (m_serial->isOpen()) {
        m_serial->close();
    }

    // 3. 记录日志 (界面 + 文件)
    QString err = ">>> [Timeout] 测试超时！强制停止串口接收。";

    if (m_logView) {
        m_logView->appendPlainText(err);
    }

    if (m_logFile && m_logFile->isOpen()) {
        m_logFile->write(err.toUtf8() + "\n");
        m_logFile->flush();
    }

    // 4. 确保界面变红 (Visual Feedback)
    // 假设 setChannelStatus(false) 会把 GroupBox 变红
    setChannelStatus(false);
    // 如果 setChannelStatus 没变色，您可以手动补一句：
    // m_group->setStyleSheet("QGroupBox { background-color: #ffcccc; }");

    // 5. 确定失败原因
    int reason = Reason_Common; // 默认为普通错误(超时/漏测)

    if (m_isImeiMismatch) {
        reason = Reason_IMEI;   // 如果之前是因为 IMEI 错导致的卡死，上报严重错误
    }

    // 6. 发送信号给 MainWindow 进行最终汇总
    emit testFinished(m_id, false, reason);
}

void DeviceChannelWidget::setBarcode(const QString &text)
{
    // 假设您的 UI 里有一个 m_lineEditScan 或者 m_cbBarcode 用于显示条码
    if (m_editBarcode) {
        // 1. 临时屏蔽信号 (防止 setText 触发 textChanged 信号导致死循环或误操作)
        bool oldState = m_editBarcode->blockSignals(true);

        // 2. 设置文本
        m_editBarcode->setText(text);

        // 3. 恢复信号
        m_editBarcode->blockSignals(oldState);
    }

}

void DeviceChannelWidget::setExpectedIdentity(const QString &key, const QString &value)
{
    // 转为大写 key 统一存储，防止大小写差异
    // trimmed() 防止隐形空格
    m_expectedIds.insert(key.toUpper(), value.trimmed());
}

QString DeviceChannelWidget::getBarcode() const {
    if (m_editBarcode) {
        return m_editBarcode->text();
    }
    return QString();
}
// ===========================================================================
// [新增/补全] 启动测试函数
// ===========================================================================
// DeviceChannelWidget.cpp

void DeviceChannelWidget::startTest(bool keepBarcode)
{
    // 【DEBUG 1】 打印函数入口，确认是否被 MainWindow 调用了
    qDebug() << ">>> [DEBUG] Ch" << m_id << ": startTest() called. keepBarcode=" << keepBarcode;

    // 1. 防重入检查
    if (m_isTesting) {
        // 【DEBUG 2】 打印被拦截的原因
        qDebug() << ">>> [DEBUG] Ch" << m_id << ": Warning - Already testing. Request ignored.";
        if (m_logView) m_logView->appendPlainText(">>> [警告] 测试正在进行中，忽略重复启动请求。");
        return;
    }

    QString savedSn;
    // A. 如果需要保留条码，先备份
    if (keepBarcode && m_editBarcode) {
        savedSn = m_editBarcode->text();
    }

    // B. 执行标准重置
    resetUI();

    // C. 如果备份了条码，现在填回去
    if (keepBarcode && m_editBarcode) {
        m_editBarcode->setValidator(nullptr);
        m_editBarcode->setText(savedSn);
    }

    // 3. 硬件启动逻辑
    // 【DEBUG 3】 检查串口状态
    if (!m_serial->isOpen()) {
        if (m_cbPort && m_cbBaud) {
            QString portName = m_cbPort->currentText();
            qDebug() << ">>> [DEBUG] Ch" << m_id << ": Attempting to open serial port:" << portName;

            m_serial->setPortName(portName);
            m_serial->setBaudRate(m_cbBaud->currentText().toInt());

            if (!m_serial->open(QIODevice::ReadWrite)) {
                // 【DEBUG 4 - 关键】 打印串口打开失败的具体原因
                qDebug() << ">>> [CRITICAL ERROR] Ch" << m_id << ": Serial Open Failed! Reason:" << m_serial->errorString();

                // 此时 UI 刚被 reset，赶紧补一句 Log 让操作员看见
                if (m_logView) m_logView->appendPlainText(QString(">>> Error: 无法打开串口 %1! 原因: %2").arg(portName).arg(m_serial->errorString()));
                return;
            }
            qDebug() << ">>> [DEBUG] Ch" << m_id << ": Serial opened successfully.";
        } else {
            qDebug() << ">>> [DEBUG] Ch" << m_id << ": ComboBox pointer is null!";
        }
    } else {
        qDebug() << ">>> [DEBUG] Ch" << m_id << ": Serial was already open.";
    }

    // 设置状态位
    m_isTesting = true;

    // 创建日志文件 (这里面我也加了 Debug)
    createLogFile();

    if (m_logView) {
        m_logView->appendPlainText(">>> 测试已启动 (监听串口数据...)");
    }

    // 启动超时倒计时
    if (m_testTimer) {
        int timeoutMs = ConfigManager::instance().getTestTimeout();
        m_testTimer->start(timeoutMs);
        if (m_logView) {
            m_logView->appendPlainText(QString(">>> 超时倒计时已启动: %1 秒").arg(timeoutMs / 1000.0));
        }
    }

    qDebug() << ">>> [DEBUG] Ch" << m_id << ": startTest() finished successfully.";
}

// ===========================================================================
    // [防漏补缺] 如果之前没有添加 createLogFile，请把这个也加上
    // ===========================================================================
void DeviceChannelWidget::createLogFile() {
    qDebug() << ">>> [DEBUG] Ch" << m_id << ": createLogFile() called.";

    // 1. 关闭旧日志
    if(m_logFile) {
        if(m_logFile->isOpen()) m_logFile->close();
        delete m_logFile;
        m_logFile = nullptr;
    }

    // 2. 生成路径
    QString dateStr = QDate::currentDate().toString("yyyyMMdd");
    QString dirPath = QString("Logs/%1").arg(dateStr);

    QDir dir;
    if(!dir.exists(dirPath)) {
        qDebug() << ">>> [DEBUG] Ch" << m_id << ": Directory does not exist. Creating:" << dirPath;
        if (!dir.mkpath(dirPath)) {
            qDebug() << ">>> [CRITICAL ERROR] Ch" << m_id << ": Failed to create directory:" << dirPath;
        }
    }

    QString fileName = QString("%1/Ch%2_%3.txt")
                           .arg(dirPath)
                           .arg(m_id)
                           .arg(QDateTime::currentDateTime().toString("HHmmss"));

    qDebug() << ">>> [DEBUG] Ch" << m_id << ": Target log file:" << fileName;

    // 3. 打开新文件
    m_logFile = new QFile(fileName);
    if(m_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        // 成功
        if (m_logView) m_logView->appendPlainText(QString(">>> Log: %1").arg(fileName));
        qDebug() << ">>> [DEBUG] Ch" << m_id << ": Log file created successfully.";
    } else {
        // 失败
        QString err = m_logFile->errorString();
        qDebug() << ">>> [CRITICAL ERROR] Ch" << m_id << ": File Open Failed! Error:" << err;
        if (m_logView) m_logView->appendPlainText(QString(">>> Warning: 创建日志文件失败! (%1)").arg(err));
    }
}

    // 在 DeviceChannelWidget.cpp 末尾添加

void DeviceChannelWidget::startTestWithBarcode(const QString &sn)
{
    // 1. 界面与内部状态重置
    if (m_editBarcode) {
        m_editBarcode->setValidator(nullptr);
        m_editBarcode->setText(sn.isEmpty() ? "NO_BARCODE" : sn);
    }

    // 2. 启动测试（内部会调用 resetUI 和 createLogFile）
    // 传入 true 表示保留刚才设置的条码显示
    startTest(true);

    // [新增] 核心修复：将条码保存到成员变量，供 performComparison 使用
    m_expectedBarcode = sn;

    // 3. 核心逻辑：如果是空条码，立即在日志中记录并判定为 NG
    if (sn.isEmpty()) {
        if (m_logFile && m_logFile->isOpen()) {
            QTextStream out(m_logFile);
            out << "[" << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "] "
                << "Error: No barcode received from SN.txt. Terminating as NG." << "\n";
        }

        // 延迟一小会儿汇报，确保 UI 状态更新完整
        QTimer::singleShot(100, this, [this](){
            // 汇报 NG 给 MainWindow
            emit testFinished(m_id, false, Reason_Common);
        });
    }
}
