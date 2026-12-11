import AudioToolbox
import CoreAudio
import CoreBluetooth
import Foundation

private let serviceID = CBUUID(string: "77e419a0-fa0b-4e47-b6f7-8c0e877cb010")
private let audioID = CBUUID(string: "77e419a0-fa0b-4e47-b6f7-8c0e877cb011")
private let gateID = CBUUID(string: "77e419a0-fa0b-4e47-b6f7-8c0e877cb012")
private let boardName = "S3 Wireless Mic Keys"

struct BridgeError: LocalizedError {
    let errorDescription: String?
    init(_ text: String) { errorDescription = text }
}

private func check(_ status: OSStatus, _ operation: String) throws {
    if status != noErr { throw BridgeError("\(operation) failed (\(status))") }
}

private let render: AURenderCallback = { _, _, _, _, frames, raw in
    guard let raw else { return noErr }
    let buffers = UnsafeMutableAudioBufferListPointer(raw)
    guard buffers.count == 1, let pcm = buffers[0].mData, buffers[0].mDataByteSize >= frames * 8 else {
        for buffer in buffers {
            if let data = buffer.mData { memset(data, 0, Int(buffer.mDataByteSize)) }
        }
        return noErr
    }
    bleMicRingRender(pcm.assumingMemoryBound(to: Float.self), frames)
    return noErr
}

final class Loopback {
    private let unit: AudioUnit

    init(selectDefault: Bool) throws {
        var list = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDevices,
            mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        let system = AudioObjectID(kAudioObjectSystemObject)
        var bytes: UInt32 = 0
        try check(AudioObjectGetPropertyDataSize(system, &list, 0, nil, &bytes), "List audio devices")
        var devices = [AudioDeviceID](repeating: 0, count: Int(bytes) / MemoryLayout<AudioDeviceID>.size)
        try check(AudioObjectGetPropertyData(system, &list, 0, nil, &bytes, &devices), "Read audio devices")
        guard let target = devices.first(where: { device in
            var name: Unmanaged<CFString>?
            var length = UInt32(MemoryLayout.size(ofValue: name))
            var property = AudioObjectPropertyAddress(mSelector: kAudioObjectPropertyName,
                mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
            return AudioObjectGetPropertyData(device, &property, 0, nil, &length, &name) == noErr
                && (name?.takeUnretainedValue() as String?) == "BlackHole 2ch"
        }) else { throw BridgeError("需要先安裝 BlackHole 2ch") }

        var rate: Float64 = 48000
        var rateProperty = AudioObjectPropertyAddress(mSelector: kAudioDevicePropertyNominalSampleRate,
            mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        try check(AudioObjectSetPropertyData(target, &rateProperty, 0, nil,
            UInt32(MemoryLayout<Float64>.size), &rate), "Set BlackHole rate")

        var componentDescription = AudioComponentDescription(componentType: kAudioUnitType_Output,
            componentSubType: kAudioUnitSubType_HALOutput, componentManufacturer: kAudioUnitManufacturer_Apple,
            componentFlags: 0, componentFlagsMask: 0)
        guard let component = AudioComponentFindNext(nil, &componentDescription) else {
            throw BridgeError("Core Audio output unavailable")
        }
        var newUnit: AudioUnit?
        try check(AudioComponentInstanceNew(component, &newUnit), "Open Core Audio unit")
        guard let newUnit else { throw BridgeError("Core Audio output unavailable") }
        var configured = false
        defer { if !configured { AudioComponentInstanceDispose(newUnit) } }

        var outputDevice = target
        try check(AudioUnitSetProperty(newUnit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global,
            0, &outputDevice, UInt32(MemoryLayout<AudioDeviceID>.size)), "Select BlackHole output")
        var format = AudioStreamBasicDescription(mSampleRate: 48000, mFormatID: kAudioFormatLinearPCM,
            mFormatFlags: kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked, mBytesPerPacket: 8,
            mFramesPerPacket: 1, mBytesPerFrame: 8, mChannelsPerFrame: 2, mBitsPerChannel: 32, mReserved: 0)
        try check(AudioUnitSetProperty(newUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input,
            0, &format, UInt32(MemoryLayout<AudioStreamBasicDescription>.size)), "Set audio stream format")
        var callback = AURenderCallbackStruct(inputProc: render, inputProcRefCon: nil)
        try check(AudioUnitSetProperty(newUnit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input,
            0, &callback, UInt32(MemoryLayout<AURenderCallbackStruct>.size)), "Set audio render callback")
        try check(AudioUnitInitialize(newUnit), "Initialize virtual microphone feed")
        try check(AudioOutputUnitStart(newUnit), "Start virtual microphone feed")

        if selectDefault {
            var selection = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultInputDevice,
                mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
            try check(AudioObjectSetPropertyData(system, &selection, 0, nil,
                UInt32(MemoryLayout<AudioDeviceID>.size), &outputDevice), "Select BlackHole microphone")
        }
        unit = newUnit
        configured = true
    }

    deinit {
        AudioOutputUnitStop(unit)
        AudioUnitUninitialize(unit)
        AudioComponentInstanceDispose(unit)
    }
}

final class Receiver: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private var central: CBCentralManager!
    private var board: CBPeripheral?
    private var audio: CBCharacteristic?
    private var gate: CBCharacteristic?
    private var expected: UInt16?
    private var samples = [Int16](repeating: 0, count: Int(BleMicSamples))
    private var packets = 0
    private var missing = 0
    private var peak = 0
    private var elapsed = 0
    private var attachedAt: Date?
    private var cancelling = false
    private var retryAfter = Date.distantPast
    private var trySavedBoard = true
    private let savedBoardKey = "S3TouchBLEMic.PairedPeripheral"
    private let probe: Bool
    private var dashboardReady = false
    private lazy var dashboard = DashboardFeed { [weak self] data in
        guard let self, dashboardReady, let board, let gate, board.state == .connected else { return }
        board.writeValue(data, for: gate, type: .withResponse)
    }

    init(probe: Bool) {
        self.probe = probe
        super.init()
        central = CBCentralManager(delegate: self, queue: nil,
            options: [CBCentralManagerOptionShowPowerAlertKey: false])
        print("MAC_BLUETOOTH_AUTHORIZATION \(CBManager.authorization.rawValue)")
        Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.tick() }
    }

    private func tick() {
        if dashboardReady { dashboard.refresh() }
        let now = Date()
        if central.state == .poweredOn && board == nil && !central.isScanning && now >= retryAfter {
            seek()
        }
        if let board, let attachedAt, now.timeIntervalSince(attachedAt) > 25 {
            if cancelling {
                if board.state == .disconnected { reset(board) }
            } else {
                print("BLE_CONNECT_TIMEOUT")
                cancelling = true
                central.cancelPeripheralConnection(board)
            }
        }
        elapsed += 1
        if probe && elapsed % 5 == 0 && packets > 0 {
            print("BLE_AUDIO packets=\(packets) missing=\(missing) peak=\(peak)")
        }
    }

    private func seek() {
        let linked = central.retrieveConnectedPeripherals(withServices: [serviceID])
        if let dial = linked.first(where: { $0.name == boardName }) { attach(dial); return }
        if !probe && trySavedBoard {
            trySavedBoard = false
            if let value = UserDefaults.standard.string(forKey: savedBoardKey),
               let id = UUID(uuidString: value),
               let dial = central.retrievePeripherals(withIdentifiers: [id]).first {
                attach(dial)
                return
            }
        }
        central.scanForPeripherals(withServices: [serviceID])
    }

    private func attach(_ dial: CBPeripheral) {
        guard board == nil else { return }
        central.stopScan()
        board = dial
        attachedAt = Date()
        print("BLE_BOARD_FOUND \(dial.name ?? "unnamed") status=\(dial.state.rawValue)")
        dial.delegate = self
        central.connect(dial)
    }

    func centralManagerDidUpdateState(_ owner: CBCentralManager) {
        print("MAC_BLUETOOTH_STATE \(owner.state.rawValue)")
        if owner.state == .poweredOn {
            if board == nil { seek() }
        } else if let board {
            reset(board)
        }
        else if owner.state == .unauthorized {
            print("Bluetooth permission required for S3 Touch BLE Mic")
        }
    }

    func centralManager(_ owner: CBCentralManager, didDiscover dial: CBPeripheral,
                        advertisementData: [String: Any], rssi: NSNumber) {
        attach(dial)
    }

    func centralManager(_ owner: CBCentralManager, didConnect dial: CBPeripheral) {
        guard board == dial, !cancelling else { return }
        attachedAt = Date()
        print("BLE_BOARD_CONNECTED")
        dial.discoverServices([serviceID])
    }

    private func reset(_ dial: CBPeripheral) {
        guard board == dial else { return }
        board = nil
        audio = nil
        gate = nil
        dashboardReady = false
        expected = nil
        attachedAt = nil
        cancelling = false
        retryAfter = Date().addingTimeInterval(2)
    }

    func centralManager(_ owner: CBCentralManager, didFailToConnect dial: CBPeripheral, error: Error?) {
        print("BLE_CONNECT_FAILED \(error?.localizedDescription ?? "")")
        reset(dial)
    }

    func centralManager(_ owner: CBCentralManager, didDisconnectPeripheral dial: CBPeripheral, error: Error?) {
        print("BLE_DISCONNECTED \(error?.localizedDescription ?? "")")
        reset(dial)
    }

    func peripheral(_ dial: CBPeripheral, didDiscoverServices error: Error?) {
        guard let service = dial.services?.first(where: { $0.uuid == serviceID }) else {
            print("BLE audio service unavailable; reconnect the updated board")
            central.cancelPeripheralConnection(dial)
            return
        }
        dial.discoverCharacteristics([audioID, gateID], for: service)
    }

    func peripheral(_ dial: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        audio = service.characteristics?.first { $0.uuid == audioID }
        gate = service.characteristics?.first { $0.uuid == gateID }
        guard let audio, gate != nil else { central.cancelPeripheralConnection(dial); return }
        dial.setNotifyValue(true, for: audio)
    }

    func peripheral(_ dial: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard characteristic == audio else { return }
        guard characteristic.isNotifying, let gate else {
            print("BLE_SUBSCRIBE_FAILED \(error?.localizedDescription ?? "")")
            central.cancelPeripheralConnection(dial)
            return
        }
        dial.writeValue(Data([1]), for: gate, type: .withResponse)
    }

    func peripheral(_ dial: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard board == dial, !cancelling, characteristic == gate else { return }
        if let error {
            print("\(dashboardReady ? "BLE_DASHBOARD_WRITE_FAILED" : "BLE_START_FAILED") \(error.localizedDescription)")
        }
        else if attachedAt != nil {
            attachedAt = nil
            print("BLE_AUDIO_LINK_READY")
            if !probe {
                UserDefaults.standard.set(dial.identifier.uuidString, forKey: savedBoardKey)
                trySavedBoard = true
                dashboardReady = true
                dashboard.reconnected()
            }
        }
    }

    func peripheral(_ dial: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard characteristic == audio, let data = characteristic.value,
              data.count == Int(BleMicPacketSize) else { return }
        var seq: UInt16 = 0
        let decoded = data.withUnsafeBytes { bytes in
            bleMicDecode(bytes.bindMemory(to: UInt8.self).baseAddress, data.count, &samples, &seq)
        }
        guard decoded else { return }
        if let expected {
            let gap = Int(seq &- expected)
            if gap > 0 && gap <= 50 {
                missing += gap
                if !probe { bleMicRingPush(nil, UInt32(gap * Int(BleMicSamples))) }
            }
        }
        expected = seq &+ 1
        packets += 1
        for sample in samples { peak = max(peak, abs(Int(sample))) }
        if !probe { bleMicRingPush(samples, UInt32(BleMicSamples)) }
        if packets == 1 { print("BLE_AUDIO_RECEIVED first packet") }
    }

    func stop() {
        if let board, let gate { board.writeValue(Data([0]), for: gate, type: .withResponse) }
        if let board { central.cancelPeripheralConnection(board) }
    }
}

final class ReceiverService {
    private var loopback: Loopback?
    private(set) var receiver: Receiver?
    private var reportedWait = false
    private let selectDefault: Bool

    init(selectDefault: Bool) {
        self.selectDefault = selectDefault
    }

    func start() throws {
        var devices = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDevices,
            mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        try check(AudioObjectAddPropertyListenerBlock(AudioObjectID(kAudioObjectSystemObject),
            &devices, .main) { [weak self] _, _ in self?.connectIfReady() }, "Watch audio devices")
        connectIfReady()
    }

    private func connectIfReady() {
        guard loopback == nil else { return }
        do {
            loopback = try Loopback(selectDefault: selectDefault)
            receiver = Receiver(probe: false)
            print("MAC_MIC_READY BlackHole 2ch")
        } catch {
            if !reportedWait { print("MAC_MIC_WAITING \(error.localizedDescription)") }
            reportedWait = true
        }
    }
}

setvbuf(stdout, nil, _IOLBF, 0)
let probe = CommandLine.arguments.contains("--probe")
let probeReceiver = probe ? Receiver(probe: true) : nil
let service = probe ? nil : ReceiverService(selectDefault: CommandLine.arguments.contains("--select-input"))
do { try service?.start() }
catch { print(error.localizedDescription); exit(2) }
signal(SIGTERM, SIG_IGN)
let terminate = DispatchSource.makeSignalSource(signal: SIGTERM, queue: .main)
terminate.setEventHandler {
    (probeReceiver ?? service?.receiver)?.stop()
    exit(0)
}
terminate.resume()
RunLoop.main.run()
