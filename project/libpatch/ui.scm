(define-module (project libpatch ui)
  #:autoload (system repl repl) (start-repl)
  #:use-module (ice-9 format)
  #:use-module (ice-9 match)
  #:use-module (ice-9 textual-ports)
  #:use-module ((ice-9 threads) #:select (current-processor-count))
  #:use-module (project build)
  #:use-module (project libpatch commands)
  #:use-module (srfi srfi-37)
  #:export (entrypoint))

;;; From (ice-9 top-repl)
(define call-with-sigint
  (if (not (provided? 'posix))
      (lambda (thunk) (thunk))
      (lambda (thunk)
        (let ((handler #f))
          (dynamic-wind
            (lambda ()
              (set! handler
                    (sigaction SIGINT
                      (lambda (sig)
                        (scm-error 'signal #f "User interrupt" '()
                                   (list sig))))))
            thunk
            (lambda ()
              (if handler
                  ;; restore Scheme handler, SIG_IGN or SIG_DFL.
                  (sigaction SIGINT (car handler) (cdr handler))
                  ;; restore original C handler.
                  (sigaction SIGINT #f))))))))

(define (libpatch-repl)
  (save-module-excursion
   (lambda ()
     (set-current-module (resolve-module '(project libpatch commands)))
     (call-with-sigint
      (lambda ()
        (and (defined? 'setlocale)
             (catch 'system-error
               (lambda ()
                 (setlocale LC_ALL ""))
               (lambda (key subr fmt args errno)
                 (format (current-error-port)
                         "warning: failed to install locale: ~a~%"
                         (strerror (car errno))))))
        (load-user-init)
        (let ((status (start-repl (current-language))))
          (run-hook exit-hook)
          status))))))

(define* (%entrypoint action
                      #:key
                      (always-make? #f)
                      (dry-run? #f)
                      (keep-going? #f)
                      (max-jobs #f))
  (parameterize ((parallel-jobs (or max-jobs (parallel-jobs))))
    (match action
          ("all" (build-project))
          ((or "check" "test") (check-project))
          ("clean" (clean-project))
          ("dist" (dist-project))
          ("help" (usage EXIT_SUCCESS))
          ("install" (install-project))
          ("install-strip" (install-project #:strip? #t))
          ("installcheck" (check-project/installed))
          ("repl" (libpatch-repl))
          ("uninstall" (uninstall-project))
          (#f (libpatch-repl))
          ((and _ action)
           (format (current-error-port) "Unknown action `~a'.\n" action)
           (usage EXIT_FAILURE)))))

(define (usage exit-code)
  (format (current-output-port) "\
Usage: ~a [OPTIONS ...] ACTION

OPTIONS:
  -h, --help                  display this message
      --emulate-make-flags    emulate make flags from parent process

ACTION:
  all             build everything
  check           run test suites
  clean           clean build directory
  dist            distribute a minimal tarball
  help            display this message
  install         install libraries and programs
  install-strip   install libraries and programs and strip them
  installcheck    run test suites with installed libraries and programs
  repl            start project REPL
  test            run test suites
  uninstall       uninstall libraries and programs
" (car (program-arguments)))
  (exit exit-code))

(define (read-parent-make-flags)
  (string-split
   (call-with-input-file (format #f "/proc/~d/cmdline" (getppid))
     get-line)
   #\00))

(define (emulate-make-flags args)
  (args-fold (cdr args)
             (list
              (option '(#\B "always-make") #f #f
                      (lambda (_ __ ___ keywords)
                        (cons*
                         #:always-make? #t
                         keywords)))
              (option '(#\j "jobs") #f #t
                      (lambda (_ __ jobs keywords)
                        (cons*
                         #:max-jobs (or (and (string->number jobs))
                                        (current-processor-count))
                         keywords)))
              (option '(#\k "keep-going") #f #f
                      (lambda (_ __ ___ keywords)
                        (cons*
                         #:keep-going? #t
                         keywords)))
              (option '(#\n "just-print" "dry-run" "recon") #f #f
                      (lambda (_ __ ___ keywords)
                        (cons*
                         #:dry-run? #t
                         keywords))))
             (lambda (_ __ ___ keywords) keywords)
             (lambda (_ keywords) keywords)
             '()))

(define (entrypoint args)

  (define options
    (list
     (option '(#\h "help") #f #f
             (lambda _ (usage EXIT_SUCCESS)))
     (option '("emulate-make-flags") #f #f
             (lambda (_ __ ___ actions keywords)
               (values actions
                       (or
                        (false-if-exception
                         (append
                          (emulate-make-flags (read-parent-make-flags))
                          keywords))
                        keywords))))))

  (call-with-values
      (lambda ()
        (args-fold (cdr args)
                   options
                   (lambda (_ name . rest)
                     (format (current-error-port)
                             "Unknown option `~a'.\n" name)
                     (usage EXIT_FAILURE))
                   (lambda (operand action keywords)
                     (values operand keywords))
                   #f
                   '()))
    (lambda (action keywords)
      (exit (apply %entrypoint action keywords)))))
