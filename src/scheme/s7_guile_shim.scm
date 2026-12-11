;; s7_guile_shim.scm — Guile compatibility shim for unmodified GNOME AisleRiot games on s7.
;; Loaded into rootlet once per s7_scheme instance before creating isolated per-game environments.

;; Match Guile integer/symbol eq? semantics (api.scm / games compare ranks & suits with eq?)
(set! (*s7* 'scheme-version) 'r5rs)

;; Module & Guile syntax forms
(define-macro (define-module . _) #f)
(define-macro (use-modules . _) #f)
(define-macro (define-public target . rest)
  `(define ,target ,@rest))
(define-macro (defmacro-public name args . body)
  `(define-macro ,(cons name args) ,@body))

(define %default-port-encoding "UTF-8")
(define (fluid-set! fluid val) #f)

;; i18n / locale helpers (Phase 0 English pass-through)
(define (gettext msg . _) msg)
(define (number->locale-string n . _) (number->string n))

;; Deep structural copy of pairs AND vectors (for def-save-var undo/redo, e.g. gaps.scm)
(define (copy-tree x)
  (cond ((pair? x)
         (cons (copy-tree (car x)) (copy-tree (cdr x))))
        ((vector? x)
         (let* ((len (vector-length x))
                (v (make-vector len)))
           (do ((i 0 (+ i 1)))
               ((= i len) v)
             (vector-set! v i (copy-tree (vector-ref x i))))))
        (else x)))

;; Arithmetic & predicates
(define (1+ x) (+ x 1))
(define (1- x) (- x 1))
(define (integer-expt base power) (expt base power))
(define (nil? x) (or (null? x) (not x)))

;; Guile value-returning and-map / or-map (also used for SRFI-1 every / any)
(define (and-map proc lst . rest)
  (if (null? rest)
      (let loop ((xs lst) (acc #t))
        (if (null? xs)
            acc
            (let ((res (proc (car xs))))
              (if res
                  (loop (cdr xs) res)
                  #f))))
      (let loop ((lists (cons lst rest)) (acc #t))
        (if (let any-null? ((ls lists))
              (and (pair? ls) (or (null? (car ls)) (any-null? (cdr ls)))))
            acc
            (let ((res (apply proc (map car lists))))
              (if res
                  (loop (map cdr lists) res)
                  #f))))))

(define (or-map proc lst . rest)
  (if (null? rest)
      (let loop ((xs lst))
        (if (null? xs)
            #f
            (or (proc (car xs))
                (loop (cdr xs)))))
      (let loop ((lists (cons lst rest)))
        (if (let any-null? ((ls lists))
              (and (pair? ls) (or (null? (car ls)) (any-null? (cdr ls)))))
            #f
            (or (apply proc (map car lists))
                (loop (map cdr lists)))))))

;; SRFI-1 list utilities
(define (last lst)
  (if (null? (cdr lst))
      (car lst)
      (last (cdr lst))))

(define every and-map)
(define any or-map)

(define (filter pred lst)
  (let loop ((xs lst) (acc '()))
    (if (null? xs)
        (reverse acc)
        (loop (cdr xs)
              (if (pred (car xs))
                  (cons (car xs) acc)
                  acc)))))

(define (find pred lst)
  (let loop ((xs lst))
    (cond ((null? xs) #f)
          ((pred (car xs)) (car xs))
          (else (loop (cdr xs))))))

(define (append-map proc lst . rest)
  (if (null? rest)
      (apply append (map proc lst))
      (apply append (apply map proc lst rest))))

(define (delete x lst . rest)
  (let ((eqfn (if (null? rest) equal? (car rest))))
    (filter (lambda (el) (not (eqfn x el))) lst)))

(define (iota count . rest)
  (let ((start (if (null? rest) 0 (car rest)))
        (step (if (or (null? rest) (null? (cdr rest))) 1 (cadr rest))))
    (let loop ((i (- count 1)) (acc '()))
      (if (< i 0)
          acc
          (loop (- i 1) (cons (+ start (* i step)) acc))))))

(define (make-list count . rest)
  (let ((fill (if (null? rest) #f (car rest))))
    (let loop ((i count) (acc '()))
      (if (<= i 0)
          acc
          (loop (- i 1) (cons fill acc))))))

(define (list-head lst k)
  (let loop ((xs lst) (n k) (acc '()))
    (if (<= n 0)
        (reverse acc)
        (loop (cdr xs) (- n 1) (cons (car xs) acc)))))

(define (take-right lst k)
  (list-tail lst (- (length lst) k)))

(define (drop-right lst k)
  (list-head lst (- (length lst) k)))

(define (list-set! lst k val)
  (set-car! (list-tail lst k) val)
  val)

;; Non-destructive stable merge sort matching Guile tie order
(define (sort lst less?)
  (define (merge a b)
    (let loop ((a a) (b b) (acc '()))
      (cond ((null? a) (append (reverse acc) b))
            ((null? b) (append (reverse acc) a))
            ((less? (car b) (car a))
             (loop a (cdr b) (cons (car b) acc)))
            (else
             (loop (cdr a) b (cons (car a) acc))))))
  (define (msort xs n)
    (cond ((<= n 1) xs)
          ((= n 2)
           (let ((x0 (car xs)) (x1 (cadr xs)))
             (if (less? x1 x0) (list x1 x0) (list x0 x1))))
          (else
           (let* ((half (quotient n 2))
                  (left (list-head xs half))
                  (right (list-tail xs half)))
             (merge (msort left half) (msort right (- n half)))))))
  (msort lst (length lst)))

;; Guile hash-table aliases (s7 make-hash-table defaults to structural equal?)
(define (hash-ref table key . rest)
  (let ((val (hash-table-ref table key)))
    (if (and (not val) (not (null? rest)))
        (car rest)
        val)))

(define (hash-set! table key val)
  (hash-table-set! table key val))

;; Guile while loop returning #f on normal exit (required by osmosis.scm)
(define-macro (while test . body)
  `(let loop ()
     (if ,test
         (begin ,@body (loop))
         #f)))
