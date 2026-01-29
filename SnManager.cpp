#include "SnManager.h"
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QMutexLocker>
#include <QRegExp>

// [新增] 初始化静态指针
SnManager* SnManager::m_instance = nullptr;

SnManager::SnManager(QObject *parent) : QObject(parent)
{
    // [新增] 构造时赋值给静态指针
    m_instance = this;
}

SnManager::~SnManager()
{
    clearData();
    // [新增] 析构时清空
    if (m_instance == this) {
        m_instance = nullptr;
    }
}

// [新增] 获取单例对象
SnManager* SnManager::instance()
{
    if (!m_instance) {
        // 如果还没有创建（防止空指针崩溃），创建一个临时的
        // 注意：正常情况下 MainWindow 会创建它
        m_instance = new SnManager();
    }
    return m_instance;
}

// 辅助函数：只提取纯数字
static QString extractDigits(const QString &input) {
    QString result;
    for (const QChar &ch : input) {
        if (ch.isDigit()) {
            result.append(ch);
        }
    }
    return result;
}

// 智能加载数据 (自动识别 IMSI 和 SN 列)
bool SnManager::loadData(const QString &filePath)
{
    QMutexLocker locker(&m_mutex);

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "SNManager: 无法打开文件" << filePath;
        return false;
    }

    m_dataMap.clear();
    QTextStream in(&file);
    in.setAutoDetectUnicode(true); // 自动处理 BOM 头

    int loadedCount = 0;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        // 兼容各种分隔符 (逗号、分号、Tab)
        QStringList parts = line.split(QRegExp("[,;\\t\\s]+"), QString::SkipEmptyParts);

        if (parts.size() >= 2) {
            // 1. 提取前两列并清洗为纯数字
            QString p1 = extractDigits(parts[0]);
            QString p2 = extractDigits(parts[1]);

            QString imsiKey, snVal;

            // 2. 【核心逻辑】 智能判断哪一列是 IMSI
            // 规则：IMSI 通常是 15 位，且以 460 (中国) 或 520 (泰国) 开头
            bool p1IsImei = (p1.length() == 15 && (p1.startsWith("460") || p1.startsWith("520")));
            bool p2IsImei = (p2.length() == 15 && (p2.startsWith("460") || p2.startsWith("520")));

            if (p1IsImei) {
                // 第一列是 IMSI
                imsiKey = p1;
                snVal = p2;
            } else if (p2IsImei) {
                // 第二列是 IMSI
                imsiKey = p2;
                snVal = p1;
            } else {
                // 无法自动判断，采用“谁长谁是IMSI”的保底策略
                if (p1.length() > p2.length()) { imsiKey = p1; snVal = p2; }
                else { imsiKey = p2; snVal = p1; }
            }

            // 3. 存入 Map
            if (!imsiKey.isEmpty()) {
                m_dataMap.insert(imsiKey, snVal);
                loadedCount++;
            }
        }
    }

    file.close();
    qDebug() << "SNManager: 加载完成. 共" << loadedCount << "条";
    return true;
}

// 核心校验函数
bool SnManager::checkIdentity(const QString &inputCode, QString &outSn)
{
    QMutexLocker locker(&m_mutex);

    // 同样对输入进行清洗，确保查表格式一致
    QString cleanInput = extractDigits(inputCode);

    if (m_dataMap.contains(cleanInput)) {
        outSn = m_dataMap.value(cleanInput);
        return true;
    }

    outSn.clear();
    return false;
}

void SnManager::clearData()
{
    QMutexLocker locker(&m_mutex);
    m_dataMap.clear();
}

int SnManager::getDataCount() const
{
    QMutexLocker locker(&m_mutex);
    return m_dataMap.size();
}
