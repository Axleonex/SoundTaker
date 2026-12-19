;nyquist plug-in
;version 4
;type analyze
;name "SoundTaker Notes"
;author "SoundTaker contributors"
;release 1
;copyright "BSD-3-Clause, see https://github.com/Axleonex/SoundTaker/blob/main/LICENSE"
;control minms "Minimum note length" int "ms" 60 30 500
;control floorlevel "Ignore audio below" int "dB" -44 -80 -10
;control channel "Stereo channel" choice "Left,Right" 0

;; BSD 3-Clause License
;;
;; Copyright (c) 2026, SoundTaker contributors
;;
;; Redistribution and use in source and binary forms, with or without
;; modification, are permitted provided that the following conditions are met:
;;
;; 1. Redistributions of source code must retain the above copyright notice, this
;;    list of conditions and the following disclaimer.
;;
;; 2. Redistributions in binary form must reproduce the above copyright notice,
;;    this list of conditions and the following disclaimer in the documentation
;;    and/or other materials provided with the distribution.
;;
;; 3. Neither the name of the copyright holder nor the names of its
;;    contributors may be used to endorse or promote products derived from
;;    this software without specific prior written permission.
;;
;; THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
;; AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
;; IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
;; DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
;; FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
;; DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
;; SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
;; CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
;; OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
;; OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

;; YIN and the peak envelope advance together, one observation per 10 ms.
;; Return region labels in selection-relative seconds. Audacity adds the offset.
(defun st-name (key)
  (format nil "~a~a" (aref #("C" "C#" "D" "D#" "E" "F" "F#" "G" "G#" "A" "A#" "B")
                           (rem key 12))
          (1- (truncate (/ key 12)))))

(defun st-labels (audio)
  (let* ((rate (snd-srate audio))
         (hop (round (* rate 0.01)))
         (dt (/ (float hop) rate))
         (limit (db-to-linear floorlevel))
         (peaks (snd-avg (snd-copy audio) hop hop op-peak))
         (pair (yin audio 35.0 85.0 hop))
         (frame 0) (start 0) (last 0) (key nil) (regions nil))
    (do ((peak (snd-fetch peaks) (snd-fetch peaks))
         (p (snd-fetch (aref pair 0)) (snd-fetch (aref pair 0)))
         (noise (snd-fetch (aref pair 1)) (snd-fetch (aref pair 1))))
        ((or (null peak) (null p) (null noise)))
      (let ((next (and (> peak limit) (< noise 0.18) (>= p 35) (<= p 85) (round p))))
        ;; Bridge one uncertain frame. Close at the last good frame.
        (when (and key (or (and next (/= next key)) (> frame last)))
          (when (>= (* 1000 dt (- last start)) minms)
            (push (list (* start dt) (* last dt) (st-name key)) regions))
          (setf key nil))
        (when next
          (unless key (setf key next start frame))
          (setf last (1+ frame))))
      (setf frame (1+ frame)))
    (when (and key (>= (* 1000 dt (- last start)) minms))
      (push (list (* start dt) (* last dt) (st-name key)) regions))
    (reverse regions)))

(defun st-analyze (track)
  (let ((audio (if (arrayp track) (aref track channel) track)))
    (if (< (snd-srate audio) 8000)
        "Use an audio track at 8000 Hz or higher."
        (or (st-labels audio) "No notes found. Select a clear solo melody or lower the dB threshold."))))

(st-analyze *track*)
