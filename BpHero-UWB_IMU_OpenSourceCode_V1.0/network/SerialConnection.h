// -------------------------------------------------------------------------------------------------------------------
//
//  File: SerialConnection.h
//
//  Copyright 2016 (c) Decawave Ltd, Dublin, Ireland.
//
//  All rights reserved.
//
//  Author:
//
// -------------------------------------------------------------------------------------------------------------------

#ifndef SERIALCONNECTION_H
#define SERIALCONNECTION_H

#include <QObject>
#include <QtSerialPort/QSerialPort>
#include <QStringList>
#include <QtNetwork/qtcpserver.h>
#include <QtNetwork/qtcpsocket.h>
#include <QDebug>
/**
* @brief SerialConnection
*        Constructor, it initialises the Serial Connection its parts
*        it is used for managing the COM port connection.
*/
class SerialConnection : public QObject
{
    Q_OBJECT
public:
    explicit SerialConnection(QObject *parent = 0);
    ~SerialConnection();

    enum ConnectionState
    {
        Disconnected = 0,
        Connecting,
        Connected,
        ConnectionFailed
    };

    enum TcpConnectionState
    {
        TcpDisconnected = 0,
        TcpConnecting,
        TcpConnected,
        TcpConnectionFailed
    };

    void findSerialDevices(); //find any tags or anchors that are connected to the PC

    int openSerialPort(QSerialPortInfo x); //open selected serial port

    QStringList portsList(); //return list of available serial ports (list of ports with tag/anchor connected)

    QSerialPort* serialPort() { return _serial; }

    QTcpSocket* tcpSocket() { return m_Socket; }

signals:
    void clearTags();
    void serialError(void);
    void getCfg(void);
    void nextCmd(void);

    void statusBarMessage(QString status);
    void connectionStateChanged(SerialConnection::ConnectionState);
    void TcpconnectionStateChanged(SerialConnection::TcpConnectionState);
    void serialOpened(QString, QString);



public slots:
    void closeConnection();
    void cancelConnection();
    int  openConnection(int index);
    void readData(void);
    void tcplisten(QString ipaddr, quint16 port);
    void tcplisten_close(void);
    void handlSocketDisconnect();

protected slots:
    void writeData(const QByteArray &data);
    void handleError(QSerialPort::SerialPortError error);

private slots:
    void handleNewConnection();
    void handleSocketError(QAbstractSocket::SocketError);
    void handleSocketReadyRead();


private:

    QSerialPort *_serial;

    QList<QSerialPortInfo>	_portInfo ;
    QStringList _ports;

    QList<QByteArray> _cmdList ;

    QString _connectionVersion;
    QString _conncectionConfig;
    bool _processingData;


    QTcpServer *m_Server;
    QTcpSocket *m_Socket;

    QString m_sLocalIP;
    QString m_sRemoteIP;
    quint16 m_sPort;
    bool isListening;
    bool isConnect;
    //QByteArray m_bufferSend;
    //QByteArray m_bufferReceive;
    void log(QString text);

};

#endif // SERIALCONNECTION_H
