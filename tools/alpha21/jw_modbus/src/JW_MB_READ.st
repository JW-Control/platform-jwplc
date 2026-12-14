(* JW_MB_READ: lee de un esclavo Modbus RTU por el RS-485 (Serial2) del JWPLC Basic.
   Un flanco de subida de REQ encola el pedido; el bus lo envía en su turno.
   FC 1 (bobinas) y 2 (entradas): QTY 1..2000, bit i en DATA[i / 16], bit i MOD 16.
   FC 3 (holding) y 4 (input registers): QTY 1..125, un registro por palabra.
   DONE o ERROR duran un scan; STATUS guarda el último resultado:
   0 OK, 5 sin respuesta, 6 CRC, 7 excepción del esclavo, 8 respuesta inválida,
   128 parámetros inválidos, 129 RS-485 no disponible, 130 sin soporte en este equipo, 132 resultado perdido. *)
FUNCTION_BLOCK JW_MB_READ
VAR_INPUT
  REQ : BOOL;
  UNIT : USINT := 1;
  FC : USINT := 3;
  ADDR : UINT;
  QTY : UINT := 1;
  TIMEOUT_MS : UINT := 250;
END_VAR
VAR_OUTPUT
  DONE : BOOL;
  BUSY : BOOL;
  ERROR : BOOL;
  STATUS : WORD;
  DATA : ARRAY[0..124] OF WORD;
END_VAR
VAR
  REQ_PREV : BOOL;
  PENDING : BOOL;
  JOB_ID : UINT;
  WORDS : UINT;
END_VAR
{external
#if defined(JWPLC_BASIC)
  uint16_t jwplc_mb_job_submit(uint8_t, uint8_t, uint16_t, uint16_t, const uint16_t *, uint16_t, uint16_t *);
  uint8_t jwplc_mb_job_poll(uint16_t, uint16_t *, uint16_t, uint16_t *);
#endif
  DONE = false;
  ERROR = false;
  const bool req = REQ;
  if (req && !REQ_PREV && !BUSY)
  {
    PENDING = true;
    BUSY = true;
    const uint16_t qty = QTY;
    const uint8_t fc = FC;
    WORDS = (fc == 1 || fc == 2) ? (uint16_t)((qty + 15) / 16) : qty;
  }
  REQ_PREV = req;

  if (PENDING)
  {
#if defined(JWPLC_BASIC)
    const uint8_t fc = FC;
    uint16_t status = 0;
    const uint16_t id = (fc >= 1 && fc <= 4)
                            ? jwplc_mb_job_submit(UNIT, fc, ADDR, QTY, nullptr, TIMEOUT_MS, &status)
                            : 0;
    if (fc < 1 || fc > 4)
    {
      status = 128;
    }
#else
    const uint16_t id = 0;
    const uint16_t status = 130;
#endif
    if (id != 0)
    {
      JOB_ID = id;
      PENDING = false;
    }
    else if (status != 0)
    {
      PENDING = false;
      BUSY = false;
      ERROR = true;
      STATUS = status;
    }
  }
#if defined(JWPLC_BASIC)
  else if (BUSY)
  {
    static uint16_t buffer[125];
    uint16_t status = 0;
    const uint8_t state = jwplc_mb_job_poll(JOB_ID, buffer, 125, &status);
    if (state != 0)
    {
      BUSY = false;
      JOB_ID = 0;
      STATUS = status;
      if (status == 0)
      {
        const uint16_t words = WORDS;
        for (uint16_t i = 0; i < words && i < 125; ++i)
        {
          DATA[i] = buffer[i];
        }
        DONE = true;
      }
      else
      {
        ERROR = true;
      }
    }
  }
#endif
}
END_FUNCTION_BLOCK
