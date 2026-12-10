// Command adapter-esp-m17 connects the M17 Project's conformance harness
// (github.com/M17-Project/m17-conformance) to the ESP-M17 code: the RF core of
// m17_modem (m17_rf.c, m17_modem.c) and the callsign/CRC code of m17_pc (m17.c).
//
// The harness starts it once per vector, writes one JSON request on stdin and
// reads one JSON response on stdout (see the harness README, "Writing an
// adapter"). Every output comes from the ESP-M17 functions; where ESP-M17 has
// no function for an operation the adapter answers "unsupported" instead of
// doing the step itself, so a pass always says something about our code.
package main

/*
#cgo CFLAGS: -O2 -I${SRCDIR}/../../../m17_modem/core -I${SRCDIR}/../../../m17_pc
#cgo LDFLAGS: -lm
#include <stdlib.h>
#include "m17_rf.h"
#include "m17_modem.h"
#include "m17.h"
#include "shim.h"
*/
import "C"

import (
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"flag"
	"fmt"
	"math"
	"os"
	"unsafe"
)

var commit = "unknown"

type request struct {
	Protocol int                        `json:"protocol"`
	ID       string                     `json:"id"`
	Op       string                     `json:"op"`
	Mode     string                     `json:"mode"`
	Inputs   map[string]json.RawMessage `json:"inputs"`
}

type response struct {
	Outputs     map[string]any `json:"outputs,omitempty"`
	Unsupported string         `json:"unsupported,omitempty"`
	Error       string         `json:"error,omitempty"`
}

type bitsJSON struct {
	Hex  string `json:"hex"`
	Bits int    `json:"bits"`
}

type unsupported string

func (u unsupported) Error() string { return string(u) }

func main() {
	info := flag.Bool("info", false, "print implementation name and version")
	flag.Parse()
	out := json.NewEncoder(os.Stdout)
	if *info {
		out.Encode(map[string]string{"implementation": "github.com/okatu3/ESP-M17", "version": commit})
		return
	}
	C.m17_rf_init()
	var req request
	if err := json.NewDecoder(os.Stdin).Decode(&req); err != nil {
		out.Encode(response{Error: "bad request: " + err.Error()})
		return
	}
	res, err := handle(req)
	if u, ok := err.(unsupported); ok {
		out.Encode(response{Unsupported: string(u)})
		return
	}
	if err != nil {
		out.Encode(response{Error: err.Error()})
		return
	}
	out.Encode(response{Outputs: res})
}

// --- conversions -----------------------------------------------------------

func inBits(req request, key string) ([]byte, error) {
	var b bitsJSON
	if err := json.Unmarshal(req.Inputs[key], &b); err != nil {
		return nil, fmt.Errorf("input %s: %w", key, err)
	}
	raw, err := hex.DecodeString(b.Hex)
	if err != nil {
		return nil, err
	}
	return unpack(raw, b.Bits), nil
}

func inBytes(req request, key string) ([]byte, error) {
	b, err := inBits(req, key)
	return pack(b), err
}

func inInt(req request, key string) (int, error) {
	var v int
	err := json.Unmarshal(req.Inputs[key], &v)
	return v, err
}

func inString(req request, key string) (string, error) {
	var v string
	err := json.Unmarshal(req.Inputs[key], &v)
	return v, err
}

func pack(bits []byte) []byte {
	out := make([]byte, (len(bits)+7)/8)
	for i, v := range bits {
		out[i/8] |= (v & 1) << (7 - i%8)
	}
	return out
}

func unpack(b []byte, n int) []byte {
	out := make([]byte, n)
	for i := range out {
		out[i] = b[i/8] >> (7 - i%8) & 1
	}
	return out
}

func bitsOut(bits []byte) bitsJSON {
	return bitsJSON{Hex: hex.EncodeToString(pack(bits)), Bits: len(bits)}
}

func bytesOut(b []byte) bitsJSON { return bitsJSON{Hex: hex.EncodeToString(b), Bits: 8 * len(b)} }

func uintOut(v uint64, n int) bitsJSON {
	b := make([]byte, n)
	for i := range b {
		b[i] = byte(v>>(n-1-i)) & 1
	}
	return bitsOut(b)
}

func cU8(b []byte) []C.uint8_t {
	out := make([]C.uint8_t, len(b)+1)
	for i, v := range b {
		out[i] = C.uint8_t(v)
	}
	return out
}

func goU8(b []C.uint8_t) []byte {
	out := make([]byte, len(b))
	for i, v := range b {
		out[i] = byte(v)
	}
	return out
}

func soft(b []byte) []C.uint16_t {
	out := make([]C.uint16_t, len(b))
	for i, v := range b {
		if v != 0 {
			out[i] = 0xFFFF
		}
	}
	return out
}

// symbolsOf maps bits to symbols with m17_rf.c's dibit table.
func symbolsOf(bits []byte) []int {
	out := make([]int, len(bits)/2)
	for i := range out {
		out[i] = int(C.shim_sym_of_dibit(C.int(bits[2*i]<<1 | bits[2*i+1])))
	}
	return out
}

func bitsOfSymbols(s []int) ([]byte, error) {
	out := make([]byte, 0, 2*len(s))
	for _, v := range s {
		found := false
		for d := 0; d < 4; d++ {
			if int(C.shim_sym_of_dibit(C.int(d))) == v {
				out = append(out, byte(d>>1), byte(d&1))
				found = true
				break
			}
		}
		if !found {
			return nil, fmt.Errorf("symbol %d is not one of +3 +1 -1 -3", v)
		}
	}
	return out, nil
}

func symsGo(s []C.int8_t) []int {
	out := make([]int, len(s))
	for i, v := range s {
		out[i] = int(v)
	}
	return out
}

func symsC(s []int) []C.int8_t {
	out := make([]C.int8_t, len(s)+1)
	for i, v := range s {
		out[i] = C.int8_t(v)
	}
	return out
}

func frameBitsOf(sym []C.int8_t) ([]byte, error) { return bitsOfSymbols(symsGo(sym)) }

// payloadSoft turns the 368 bits after the sync burst of a 384-bit frame into
// the receiver's soft bits.
func payloadSoft(frame []byte) []C.uint16_t { return soft(frame[16:384]) }

// --- the ops ---------------------------------------------------------------

func handle(req request) (map[string]any, error) {
	switch req.Op {
	case "crc16":
		b, err := inBits(req, "data")
		if err != nil {
			return nil, err
		}
		if len(b)%8 != 0 {
			return nil, unsupported("m17_crc works on whole bytes")
		}
		d := cU8(pack(b))
		return map[string]any{"crc": uintOut(uint64(C.m17_crc(&d[0], C.size_t(len(b)/8))), 16)}, nil

	case "callsign_encode":
		s, err := inString(req, "callsign")
		if err != nil {
			return nil, err
		}
		cs := C.CString(s)
		defer C.free(unsafe.Pointer(cs))
		var a [6]C.uint8_t
		if !C.m17_encode_call(cs, &a[0]) {
			return map[string]any{"rejected": "m17_encode_call refused it"}, nil
		}
		return map[string]any{"address": bytesOut(goU8(a[:]))}, nil

	case "callsign_decode":
		a, err := inBytes(req, "address")
		if err != nil {
			return nil, err
		}
		ca := cU8(a)
		var buf [C.M17_CALL_LEN]C.char
		C.m17_decode_call(&ca[0], &buf[0])
		s := C.GoString(&buf[0])
		// m17_decode_call has no categories; the adapter reads them off its text.
		cat := "standard"
		switch {
		case s == "@ALL":
			cat = "broadcast"
		case s == "" || s == "#":
			cat = "reserved"
		case s[0] == '#':
			cat = "extended"
		}
		res := map[string]any{"category": cat}
		if cat == "standard" || cat == "extended" {
			res["callsign"] = s
		}
		return res, nil

	case "golay24_encode":
		b, err := inBits(req, "data")
		if err != nil {
			return nil, err
		}
		var v uint64
		for _, x := range b {
			v = v<<1 | uint64(x)
		}
		return map[string]any{"codeword": uintOut(uint64(C.m17_golay24_encode(C.uint16_t(v))), 24)}, nil

	case "golay24_decode":
		b, err := inBits(req, "codeword")
		if err != nil {
			return nil, err
		}
		var v uint64
		for _, x := range b {
			v = v<<1 | uint64(x)
		}
		var d C.uint16_t
		e := C.m17_golay24_decode(C.uint32_t(v), &d)
		res := map[string]any{"uncorrectable": e < 0}
		if e >= 0 {
			res["data"] = uintOut(uint64(d), 12)
		}
		return res, nil

	case "conv_encode":
		b, err := inBits(req, "type1")
		if err != nil {
			return nil, err
		}
		in := cU8(b)
		out := make([]C.uint8_t, 2*(len(b)+4))
		n := C.m17_conv_encode(&in[0], C.int(len(b)), &out[0])
		return map[string]any{"type2": bitsOut(goU8(out[:n]))}, nil

	case "puncture":
		b, err := inBits(req, "type2")
		if err != nil {
			return nil, err
		}
		p, err := pattern(req)
		if err != nil {
			return nil, err
		}
		in := cU8(b)
		out := make([]C.uint8_t, len(b)+1)
		n := C.shim_puncture(&in[0], C.int(len(b)), C.int(p), &out[0])
		return map[string]any{"type3": bitsOut(goU8(out[:n]))}, nil

	case "viterbi_decode":
		b, err := inBits(req, "type3")
		if err != nil {
			return nil, err
		}
		p, err := pattern(req)
		if err != nil {
			return nil, err
		}
		n1, err := inInt(req, "type1_bits")
		if err != nil {
			return nil, err
		}
		full := 2 * (n1 + 4)
		s := soft(b)
		t2 := make([]C.uint16_t, full)
		C.shim_depuncture(&s[0], C.int(full), C.int(p), &t2[0])
		t1 := make([]C.uint8_t, n1)
		C.m17_viterbi(&t2[0], C.int(full), &t1[0], C.int(n1))
		return map[string]any{"type1": bitsOut(goU8(t1))}, nil

	case "interleave", "deinterleave":
		b, err := inBits(req, "bits")
		if err != nil {
			return nil, err
		}
		out := make([]byte, 368)
		for i := 0; i < 368; i++ {
			j := int(C.m17_interleave_index(C.int(i)))
			if req.Op == "interleave" {
				out[i] = b[j]
			} else {
				out[j] = b[i]
			}
		}
		key := req.Op + "d"
		return map[string]any{key: bitsOut(out)}, nil

	case "randomize", "derandomize":
		b, err := inBits(req, "bits")
		if err != nil {
			return nil, err
		}
		out := make([]byte, len(b))
		for i := range b {
			out[i] = b[i] ^ byte(C.shim_rand_bit(C.int(i)))
		}
		return map[string]any{req.Op + "d": bitsOut(out)}, nil

	case "bits_to_symbols":
		b, err := inBits(req, "bits")
		if err != nil {
			return nil, err
		}
		return map[string]any{"symbols": symbolsOf(b)}, nil

	case "symbols_to_bits":
		var s []int
		if err := json.Unmarshal(req.Inputs["symbols"], &s); err != nil {
			return nil, err
		}
		b, err := bitsOfSymbols(s)
		if err != nil {
			return nil, err
		}
		return map[string]any{"bits": bitsOut(b)}, nil

	case "preamble":
		next, err := inString(req, "next_sync")
		if err != nil {
			return nil, err
		}
		if next != "lsf" {
			return nil, unsupported("m17_rf_preamble makes the LSF preamble only")
		}
		var s [C.M17_SYMS_PER_FRAME]C.int8_t
		C.m17_rf_preamble(&s[0])
		return map[string]any{"symbols": symsGo(s[:])}, nil

	case "eot":
		var s [C.M17_SYMS_PER_FRAME]C.int8_t
		C.m17_rf_eot(&s[0])
		b, err := frameBitsOf(s[:])
		if err != nil {
			return nil, err
		}
		return map[string]any{"symbols": symsGo(s[:]), "bits": bitsOut(b)}, nil

	case "lsf_encode":
		var l []byte
		for _, k := range []string{"dst", "src", "type", "meta"} {
			b, err := inBytes(req, k)
			if err != nil {
				return nil, err
			}
			l = append(l, b...)
		}
		if len(l) != 28 {
			return nil, fmt.Errorf("LSF fields are %d bytes, not 28", len(l))
		}
		cl := cU8(l)
		crc := uint16(C.m17_crc(&cl[0], 28))
		l = append(l, byte(crc>>8), byte(crc))
		cl = cU8(l)
		var s [C.M17_SYMS_PER_FRAME]C.int8_t
		C.m17_rf_lsf_frame(&cl[0], &s[0])
		f, err := frameBitsOf(s[:])
		if err != nil {
			return nil, err
		}
		return map[string]any{"crc": uintOut(uint64(crc), 16), "type1": bytesOut(l), "frame": bitsOut(f), "symbols": symsGo(s[:])}, nil

	case "lsf_decode":
		f, err := inBits(req, "frame")
		if err != nil {
			return nil, err
		}
		s := payloadSoft(f)
		var l [30]C.uint8_t
		var info C.m17_rx_info_t
		ok := C.m17_rf_decode_lsf(&s[0], &l[0], &info)
		b := goU8(l[:])
		return map[string]any{"type1": bytesOut(b), "dst": bytesOut(b[0:6]), "src": bytesOut(b[6:12]), "type": bytesOut(b[12:14]),
			"meta": bytesOut(b[14:28]), "crc": bytesOut(b[28:30]), "crc_ok": bool(ok)}, nil

	case "stream_encode":
		l, err := inBytes(req, "lsf")
		if err != nil {
			return nil, err
		}
		cnt, err := inInt(req, "lich_cnt")
		if err != nil {
			return nil, err
		}
		fb, err := inBytes(req, "fn")
		if err != nil {
			return nil, err
		}
		pl, err := inBytes(req, "payload")
		if err != nil {
			return nil, err
		}
		fn := uint16(fb[0])<<8 | uint16(fb[1])
		// m17_rf_stream_frame takes the LICH counter from FN mod 6.
		if int(fn&0x7FFF)%6 != cnt {
			return nil, unsupported("m17_rf_stream_frame derives LICH_CNT from FN mod 6; this vector sets them apart")
		}
		cl, cp := cU8(l), cU8(pl)
		var s [C.M17_SYMS_PER_FRAME]C.int8_t
		C.m17_rf_stream_frame(&cl[0], C.uint16_t(fn&0x7FFF), C.bool(fn&0x8000 != 0), &cp[0], &s[0])
		f, err := frameBitsOf(s[:])
		if err != nil {
			return nil, err
		}
		return map[string]any{"frame": bitsOut(f), "symbols": symsGo(s[:])}, nil

	case "stream_decode":
		f, err := inBits(req, "frame")
		if err != nil {
			return nil, err
		}
		s := payloadSoft(f)
		var r C.m17_stream_rx_t
		C.m17_rf_decode_stream(&s[0], &r)
		lich := goU8(r.lich[:])
		fn := uint64(r.fn)
		if r.last {
			fn |= 0x8000
		}
		res := map[string]any{"lich_ok": r.lich_cnt >= 0, "lich": bytesOut(lich), "lich_chunk": bytesOut(lich[:5]),
			"fn": uintOut(fn, 16), "payload": bytesOut(goU8(r.payload[:]))}
		res["lich_cnt"] = int(lich[5] >> 5)
		return res, nil

	case "tx_encode":
		return txEncode(req)

	case "tx_decode":
		var syms []int
		if err := json.Unmarshal(req.Inputs["symbols"], &syms); err != nil {
			return nil, err
		}
		// Through the real receiver path: symbols -> m17_mod -> m17_demod.
		pad := make([]int, 0)
		all := append(append(append(pad, make([]int, 96)...), syms...), make([]int, 96)...)
		cs := symsC(all)
		pcm := make([]C.int16_t, len(all)*C.M17_SPS)
		C.shim_mod(&cs[0], C.int(len(all)), 8000, &pcm[0])
		return decodePCM(pcm)

	case "baseband_decode":
		rate, err := inInt(req, "sample_rate")
		if err != nil {
			return nil, err
		}
		if rate != C.M17_FS {
			return nil, unsupported("m17_demod runs at 48 kHz only")
		}
		path, err := inString(req, "samples_file")
		if err != nil {
			return nil, err
		}
		raw, err := os.ReadFile(path)
		if err != nil {
			return nil, err
		}
		n := len(raw) / 4
		pcm := make([]C.int16_t, n+4800)
		for i := 0; i < n; i++ {
			hz := math.Float32frombits(binary.LittleEndian.Uint32(raw[4*i:]))
			v := float64(hz) * 3.0 // 2400 Hz (+3) -> 7200
			v = math.Max(-32767, math.Min(32767, v))
			pcm[i] = C.int16_t(v)
		}
		return decodePCM(pcm)
	}
	return nil, unsupported("ESP-M17 has no function for " + req.Op)
}

func pattern(req request) (int, error) {
	p, err := inString(req, "pattern")
	if err != nil {
		return 0, err
	}
	switch p {
	case "P1":
		return 1, nil
	case "P2":
		return 2, nil
	}
	return 0, unsupported("ESP-M17 has no puncture pattern " + p)
}

func txEncode(req request) (map[string]any, error) {
	var mode string
	json.Unmarshal(req.Inputs["mode"], &mode)
	if mode != "stream" {
		return nil, unsupported("ESP-M17 main has no " + mode + " mode on the air")
	}
	l, err := inBytes(req, "lsf")
	if err != nil {
		return nil, err
	}
	var pls []bitsJSON
	if err := json.Unmarshal(req.Inputs["payloads"], &pls); err != nil {
		return nil, err
	}
	cl := cU8(l)
	var out []int
	var s [C.M17_SYMS_PER_FRAME]C.int8_t
	// The order m17_pc and m17_modem transmit in: preamble, LSF, stream frames (FN from 0, last one flagged), EoT.
	C.m17_rf_preamble(&s[0])
	out = append(out, symsGo(s[:])...)
	C.m17_rf_lsf_frame(&cl[0], &s[0])
	out = append(out, symsGo(s[:])...)
	for i, p := range pls {
		raw, _ := hex.DecodeString(p.Hex)
		cp := cU8(raw)
		C.m17_rf_stream_frame(&cl[0], C.uint16_t(i), C.bool(i == len(pls)-1), &cp[0], &s[0])
		out = append(out, symsGo(s[:])...)
	}
	C.m17_rf_eot(&s[0])
	out = append(out, symsGo(s[:])...)
	return map[string]any{"symbols": out}, nil
}

// decodePCM runs m17_demod over 48 kHz samples and decodes what it finds with
// m17_rf_decode_lsf / m17_rf_decode_stream.
func decodePCM(pcm []C.int16_t) (map[string]any, error) {
	max := len(pcm)/(192*C.M17_SPS) + 8
	frames := make([]C.shim_frame_t, max)
	n := int(C.shim_demod(&pcm[0], C.int(len(pcm)), &frames[0], C.int(max)))
	res := map[string]any{}
	fns := []int{}
	pls := []bitsJSON{}
	eos := false
	stream := false
	nstream := 0
	var lich C.m17_lich_asm_t
	C.m17_lich_reset(&lich)
	for i := 0; i < n; i++ {
		f := &frames[i]
		switch f._type {
		case C.M17_FR_LSF:
			var l [30]C.uint8_t
			ok := C.m17_rf_decode_lsf(&f.soft[0], &l[0], nil)
			if ok && l[13]&1 == 0 {
				return nil, unsupported("packet mode LSF: ESP-M17 main does not receive packets")
			}
			if _, seen := res["lsf"]; !seen || bool(ok) {
				res["lsf"] = bytesOut(goU8(l[:]))
				res["lsf_crc_ok"] = bool(ok)
			}
		case C.M17_FR_STREAM:
			stream = true
			var r C.m17_stream_rx_t
			C.m17_rf_decode_stream(&f.soft[0], &r)
			idx := nstream
			nstream++
			if _, seen := res["lsf"]; !seen && bool(C.m17_lich_push(&lich, &r)) {
				res["lsf"] = bytesOut(goU8(lich.lsf[:]))
				res["lsf_crc_ok"] = true
				res["lsf_complete_frame"] = idx
			}
			if !C.m17_rf_stream_ok(&r) {
				continue // lost: not delivered
			}
			fn := int(r.fn)
			if r.last {
				fn |= 0x8000
				eos = true
			}
			fns = append(fns, fn)
			pls = append(pls, bytesOut(goU8(r.payload[:])))
		case C.M17_FR_PACKET, C.M17_FR_BERT:
			return nil, unsupported("ESP-M17 main does not decode packet or BERT frames")
		}
	}
	if stream {
		res["fns"] = fns
		res["payloads"] = pls
		res["eos"] = eos
	}
	return res, nil
}
